/*
 *    Hardinfo2 - System information and benchmark
 *    Copyright (C) 2003-2007 L. A. F. Pereira <l@tia.mat.br>
 *    Copyright (C) 2024-2026 hardinfo2 project
 *
 *    This program is free software; you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License as published by
 *    the Free Software Foundation, version 2 or later.
 *
 *    This program is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with this program; if not, write to the Free Software
 *    Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301 USA
 */
#define _GNU_SOURCE

#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <math.h>

#include <gtk/gtk.h>
#include <glib/gstdio.h>
#include <gio/gio.h>
#include <stdbool.h>

#if GTK_CHECK_VERSION(3, 0, 0)
#include <cairo.h>
#endif

#include "config.h"

#include "hardinfo.h"

#include "shell.h"
#include "shellapp.h"
#include "shellrows.h"
#include "syncmanager.h"
#include "iconcache.h"
#include "menu.h"
#include "uri_handler.h"

#include "callbacks.h"


static Shell *shell;
static GHashTable *update_tbl;
gchar *lginterval;

struct UpdateTableItem {
    HiInfoRow *row;
    GtkWidget *widget;
};

static void info_selected(GObject *selection, GParamSpec *pspec, gpointer data);
static void show_details(GKeyFile *file, ShellModuleEntry *entry);
static void clear_updates(void);
static void schedule_update(guint ms, const char *key, gboolean reload, gboolean rescan);
static void load_page(gboolean refresh, gboolean periodic);
static void request_detail(const char *tag);
static void info_tree_set_headers_visible(gboolean visible);

Shell *shell_get_main_shell(void)
{
    return shell;
}

void shell_toast(const char *message)
{
    if (shell && !shell->closing)
        adw_toast_overlay_add_toast(ADW_TOAST_OVERLAY(shell->toasts), adw_toast_new(message));
}

/* Modules also call these from CLI benchmarks and background scans. */
void shell_view_set_enabled(gboolean enabled) { }
void shell_status_update(const char *message)
{
    if (!params.gui_running && !params.quiet)
        fprintf(stderr, "\033[2K\033[40;32;1m %s\033[0m\r", message);
}

/* GtkLabel also supports links which Pango alone does not recognize. */
static char *without_links(const char *value)
{
    if (!value || !strstr(value, "<a "))
        return NULL;
    g_autoptr(GRegex) links = g_regex_new("<a href=\"https?://[^\"<>]*\">([^<>]*)</a>", 0, 0, NULL);
    return g_regex_replace(links, value, -1, 0, "\\1", 0, NULL);
}

static char *plain_text(const char *value)
{
    g_autofree char *unlinked = without_links(value);
    char *text = NULL;
    if (value && pango_parse_markup(unlinked ? unlinked : value, -1, 0, NULL, &text, NULL, NULL))
        return text;
    return g_strdup(value ? value : "");
}

static char *safe_markup(const char *value)
{
    if (!value)
        return g_strdup("");
    g_autofree char *unlinked = without_links(value);
    if (pango_parse_markup(unlinked ? unlinked : value, -1, 0, NULL, NULL, NULL, NULL))
        return g_strdup(value);
    return g_markup_escape_text(value, -1);
}

static gint natural_strcmp(const gchar *a, const gchar *b) {
    const gchar *pa, *pb;
    gint len_a, len_b;

    if (!a && !b)
        return 0;
    if (!a)
        return -1;
    if (!b)
        return 1;

    while (*a && *b) {
        if ((g_ascii_isdigit(*a) || ((*a == '-' || *a == '+') && g_ascii_isdigit(*(a+1)))) &&
            (g_ascii_isdigit(*b) || ((*b == '-' || *b == '+') && g_ascii_isdigit(*(b+1))))) {

            gboolean neg_a = (*a == '-');
            gboolean neg_b = (*b == '-');

            if (*a == '-' || *a == '+')
                a++;
            if (*b == '-' || *b == '+')
                b++;

            while (*a == '0')
                a++;
            while (*b == '0')
                b++;

            pa = a;
            pb = b;

            while (g_ascii_isdigit(*a))
                a++;
            while (g_ascii_isdigit(*b))
                b++;

            len_a = a - pa;
            len_b = b - pb;

            if (neg_a == neg_b) {
                if (len_a != len_b)
                    return neg_a ? (len_b - len_a) : (len_a - len_b);
                while (pa < a) {
                    if (*pa != *pb)
                        return neg_a ? (*pb - *pa) : (*pa - *pb);
                    pa++; pb++;
                }
            } else {
                return neg_a ? -1 : 1;
            }
        } else {
            if (*a != *b)
                return (guchar)*a - (guchar)*b;
            a++; b++;
        }
    }
    return *a ? 1 : (*b ? -1 : 0);
}

/*
 * Sorting.  Every column gets a GtkCustomSorter built from one of the three
 * callbacks below; the column id travels in user_data.  All of them are total
 * orderings, so GtkSortListModel may reorder rows on its own.
 */
static gint
info_row_strcmp(gconstpointer a, gconstpointer b, gpointer user_data)
{
    switch (GPOINTER_TO_INT(user_data)) {
    case INFO_COL_NAME:
        return g_strcmp0(hi_info_row_get_name((HiInfoRow *)a),
                         hi_info_row_get_name((HiInfoRow *)b));
    case INFO_COL_EXTRA1:
        return g_strcmp0(hi_info_row_get_extra1((HiInfoRow *)a),
                         hi_info_row_get_extra1((HiInfoRow *)b));
    case INFO_COL_EXTRA2:
        return g_strcmp0(hi_info_row_get_extra2((HiInfoRow *)a),
                         hi_info_row_get_extra2((HiInfoRow *)b));
    default:
        return g_strcmp0(hi_info_row_get_value((HiInfoRow *)a),
                         hi_info_row_get_value((HiInfoRow *)b));
    }
}

static gint
info_row_natural_compare(gconstpointer a, gconstpointer b, gpointer user_data)
{
    switch (GPOINTER_TO_INT(user_data)) {
    case INFO_COL_NAME:
        return natural_strcmp(hi_info_row_get_name((HiInfoRow *)a),
                              hi_info_row_get_name((HiInfoRow *)b));
    case INFO_COL_EXTRA1:
        return natural_strcmp(hi_info_row_get_extra1((HiInfoRow *)a),
                              hi_info_row_get_extra1((HiInfoRow *)b));
    case INFO_COL_EXTRA2:
        return natural_strcmp(hi_info_row_get_extra2((HiInfoRow *)a),
                              hi_info_row_get_extra2((HiInfoRow *)b));
    default:
        return natural_strcmp(hi_info_row_get_value((HiInfoRow *)a),
                              hi_info_row_get_value((HiInfoRow *)b));
    }
}

static time_t parse_boot_date(const char *str) {
    /* format: "Www Mmm dd hh:mm:ss yyyy" or "Www Mmm d hh:mm:ss yyyy" */
    struct tm tm = {0};
    char mon[4] = {0};
    int day, year, hour, min, sec, i;
    static const char *months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec", NULL };

    if (!str)
        return 0;

    if (sscanf(str, "%*3s %3s %d %d:%d:%d %d", mon, &day, &hour, &min, &sec, &year) >= 6) {
        i=0;
        while(months[i]) {
            if (g_ascii_strcasecmp(mon, months[i]) == 0) {
              tm.tm_mon = i;
              break;
            }
	    i++;
        }

        tm.tm_mday = day;
        tm.tm_year = year - 1900;
        tm.tm_hour = hour;
        tm.tm_min = min;
        tm.tm_sec = sec;

        return mktime(&tm);
    }

    return 0;
}


static gint
info_row_date_compare(gconstpointer a, gconstpointer b, gpointer user_data)
{
    const char *sa, *sb;

    switch (GPOINTER_TO_INT(user_data)) {
    case INFO_COL_NAME:
        sa = hi_info_row_get_name((HiInfoRow *)a);
        sb = hi_info_row_get_name((HiInfoRow *)b);
        break;
    case INFO_COL_EXTRA1:
        sa = hi_info_row_get_extra1((HiInfoRow *)a);
        sb = hi_info_row_get_extra1((HiInfoRow *)b);
        break;
    case INFO_COL_EXTRA2:
        sa = hi_info_row_get_extra2((HiInfoRow *)a);
        sb = hi_info_row_get_extra2((HiInfoRow *)b);
        break;
    default:
        sa = hi_info_row_get_value((HiInfoRow *)a);
        sb = hi_info_row_get_value((HiInfoRow *)b);
        break;
    }

    time_t ta = parse_boot_date(sa), tb = parse_boot_date(sb);
    if (ta == tb)
        return 0;
    return ta < tb ? -1 : 1;
}

/* Keeps a group's rows together, with the group's heading on top of them: the
 * group index is compared first and headings beat plain rows, so the column
 * sorter chained after this one only ever orders the field rows inside a group.
 * Rows that compare equal keep their model order (GtkSortListModel is a stable
 * sort), which is the emission order coming from the module. */
static gint
info_row_group_compare(gconstpointer a, gconstpointer b, gpointer user_data)
{
    gint ga = hi_info_row_get_group((HiInfoRow *)a);
    gint gb = hi_info_row_get_group((HiInfoRow *)b);
    gboolean ha, hb;

    (void)user_data;
    if (ga != gb)
        return ga < gb ? -1 : 1;

    ha = hi_info_row_is_group((HiInfoRow *)a);
    hb = hi_info_row_is_group((HiInfoRow *)b);
    if (ha != hb)
        return ha ? -1 : 1;

    return 0;
}

/* The sorter installed on the sort model: group order first, then whatever the
 * column headers say.  A fresh sorter is built for every rebuild because
 * gtk_sort_list_model_set_sorter() ignores a sorter it is already holding, and
 * the model has to be told to re-sort after the rows were replaced. */
static GtkSorter *
info_tree_new_sorter(ShellInfoTree *info)
{
    GtkMultiSorter *multi = GTK_MULTI_SORTER(gtk_multi_sorter_new());

    gtk_multi_sorter_append(multi,
        GTK_SORTER(gtk_custom_sorter_new(info_row_group_compare, NULL, NULL)));
    gtk_multi_sorter_append(multi,
        g_object_ref(gtk_column_view_get_sorter(GTK_COLUMN_VIEW(info->view))));

    return GTK_SORTER(multi);
}

/* The progress column holds a number in the row's "progress" field, not a
 * string, so it needs its own sorter. */
static gint
info_row_progress_compare(gconstpointer a, gconstpointer b, gpointer user_data)
{
    double pa = hi_info_row_get_progress((HiInfoRow *)a);
    double pb = hi_info_row_get_progress((HiInfoRow *)b);

    (void)user_data;
    if (pa == pb)
        return 0;
    return pa < pb ? -1 : 1;
}

/* Case insensitive substring match over every text field of a row, so a
 * search finds values that are only shown in a column currently hidden. */
static gboolean
row_matches_search(HiInfoRow *row, const gchar *search_text)
{
    static const gchar *fields[5];
    const gchar *search_lower;
    gboolean found = FALSE;
    guint i;

    fields[0] = hi_info_row_get_name(row);
    fields[1] = hi_info_row_get_value(row);
    fields[2] = hi_info_row_get_data(row);
    fields[3] = hi_info_row_get_extra1(row);
    fields[4] = hi_info_row_get_extra2(row);
    search_lower = g_utf8_strdown(search_text, -1);

    for (i = 0; i < G_N_ELEMENTS(fields) && !found; i++) {
        if (!fields[i] || !*fields[i])
            continue;
        gchar *cell_lower = g_utf8_strdown(fields[i], -1);
        found = strstr(cell_lower, search_lower) != NULL;
        g_free(cell_lower);
    }

    g_free((gpointer)search_lower);
    return found;
}

// state for "find next"
static gchar *current_search_text = NULL;
/* Position in the sorted model of the last match, or -1. */
static gint last_search_position = -1;
static gboolean search_wrapped = FALSE;

#define INFO_N_ROWS(shell) ((gint)g_list_model_get_n_items(G_LIST_MODEL((shell)->info_tree->sort)))

static void
select_and_scroll_to_found_item(guint position)
{
    gtk_single_selection_set_selected(shell->info_tree->selection, position);
    gtk_column_view_scroll_to(GTK_COLUMN_VIEW(shell->info_tree->view), position,
                              NULL, GTK_LIST_SCROLL_SELECT | GTK_LIST_SCROLL_FOCUS,
                              NULL);
    last_search_position = (gint)position;
}

static gboolean
search_row_at(GListModel *model, guint position, const gchar *search_text)
{
    gpointer item = g_list_model_get_item(model, position);
    gboolean found;

    if (item == NULL)
        return FALSE;
    found = (HI_IS_INFO_ROW(item) && !hi_info_row_is_group(HI_INFO_ROW(item))
             && row_matches_search(HI_INFO_ROW(item), search_text));
    g_object_unref(item);

    if (found)
        select_and_scroll_to_found_item(position);
    return found;
}

/* Walks the visible (sorted) rows looking for search_text, continuing after
 * the previous match and wrapping around once. */
static gboolean
search_info_list(const gchar *search_text, gboolean find_next)
{
    GListModel *model;
    gint n, start, i;
    gboolean found = FALSE;

    if (!search_text || !*search_text)
        return FALSE;

    model = G_LIST_MODEL(shell->info_tree->sort);
    n = (gint)g_list_model_get_n_items(model);
    if (n == 0)
        return FALSE;

    if (find_next && last_search_position >= 0) {
        start = last_search_position + 1;
        if (start >= n)
            start = 0;
    } else {
        start = 0;
        search_wrapped = FALSE;
    }

    for (i = start; i < n && !found; i++)
        found = search_row_at(model, (guint)i, search_text);

    if (!found && !search_wrapped) {
        search_wrapped = TRUE;
        for (i = 0; i < start && !found; i++)
            found = search_row_at(model, (guint)i, search_text);
    }

    search_wrapped = FALSE;
    return found;
}

void on_search_clicked(GtkWidget *widget, gpointer data)
{
    const gchar *search_text;
    gboolean find_next = FALSE;
    gboolean found = FALSE;

    if (!shell || !shell->search_entry)
	return;

    search_text = gtk_editable_get_text(GTK_EDITABLE(shell->search_entry));

    if (shell->view_type == SHELL_VIEW_DETAIL) {
	shell_toast(_("No matches"));
	gtk_editable_select_region(GTK_EDITABLE(shell->search_entry), 0, 0);
	return;
    }

    if (g_strcmp0(current_search_text, search_text) == 0) {
	find_next = TRUE;
    } else {
	g_clear_pointer(&current_search_text, g_free);

	last_search_position = -1;
	search_wrapped = FALSE;
	current_search_text = g_strdup(search_text);
    }

    if (search_text && *search_text && shell->info_tree && shell->info_tree->view)
	found = search_info_list(search_text, find_next);

    if (!found && search_text && *search_text)
        shell_toast(_("No matches"));

    gtk_editable_select_region(GTK_EDITABLE(shell->search_entry), 0, 0);
}

static GAction *lookup_action(const gchar * action_name)
{
    if (!params.gui_running || !shell || !GTK_IS_WINDOW(shell->window))
	return NULL;

    return g_action_map_lookup_action(G_ACTION_MAP(shell->window), action_name);
}

void shell_action_set_enabled(const gchar * action_name, gboolean setting)
{
    GAction *action = lookup_action(action_name);

    if (action)
	g_simple_action_set_enabled(G_SIMPLE_ACTION(action), setting);
}

void shell_action_set_active(const gchar * action_name, gboolean setting)
{
    GAction *action = lookup_action(action_name);

    if (action && G_IS_SIMPLE_ACTION(action))
	g_simple_action_set_state(G_SIMPLE_ACTION(action),
				  g_variant_new_boolean(setting));
}

static void destroy_update_tbl_value(gpointer data)
{
    struct UpdateTableItem *item = (struct UpdateTableItem *)data;

    g_clear_object(&item->row);
    g_clear_object(&item->widget);
    g_free(item);
}

static void append_row_to_clipboard_text(GString *clipboard_text, GtkColumnView *view,
                                          const gchar *name, const gchar *value,
                                          const gchar *extra1, const gchar *extra2,
                                          gdouble progress) {
    Shell *shell = shell_get_main_shell();
    GListModel *columns = gtk_column_view_get_columns(view);
    gboolean first = TRUE;
    for (guint i = 0; i < g_list_model_get_n_items(columns); i++) {
        g_autoptr(GtkColumnViewColumn) col = g_list_model_get_item(columns, i);
        if (!gtk_column_view_column_get_visible(col))
            continue;
        const char *cell = col == shell->info_tree->col_textvalue ? name :
                           col == shell->info_tree->col_extra1 ? extra1 :
                           col == shell->info_tree->col_extra2 ? extra2 : value;
        g_autofree char *text = plain_text(cell);
        if (!first)
            g_string_append_c(clipboard_text, '\t');
        g_string_append(clipboard_text, text);
        first = FALSE;
    }
}

static void copy_rows_to_clipboard(GtkWidget *view, gboolean copy_all) {
    ShellInfoTree *info = shell->info_tree;
    GListModel *model = G_LIST_MODEL(info->sort);
    GString *clipboard_text = g_string_new("");
    guint i, start, end;
    gboolean first = TRUE;

    if (copy_all) {
        start = 0;
        end = g_list_model_get_n_items(model);
    } else {
        guint pos = gtk_single_selection_get_selected(info->selection);

        if (pos == GTK_INVALID_LIST_POSITION) {
            g_string_free(clipboard_text, TRUE);
            return;
        }
        start = pos;
        end = pos + 1;
    }

    for (i = start; i < end; i++) {
        HiInfoRow *row = g_list_model_get_item(model, i);

        if (row == NULL)
            continue;

        /* Group headings are not data, so they are left out of a copy. */
        if (hi_info_row_is_group(row)) {
            g_object_unref(row);
            continue;
        }

        if (!first)
            g_string_append(clipboard_text, "\n");

        append_row_to_clipboard_text(clipboard_text, GTK_COLUMN_VIEW(view),
                                     hi_info_row_get_name(row),
                                     hi_info_row_get_value(row),
                                     hi_info_row_get_extra1(row),
                                     hi_info_row_get_extra2(row),
                                     hi_info_row_get_progress(row));

        g_object_unref(row);
        first = FALSE;
    }

    if (first) {
        g_string_free(clipboard_text, TRUE);
        return;
    }

    gdk_clipboard_set_text(gdk_display_get_clipboard(gdk_display_get_default()),
                           clipboard_text->str);

    g_string_free(clipboard_text, TRUE);
    shell_toast(_("Copied to clipboard"));
}

static void context_menu_popup_at_pointer(GtkGestureClick *gesture,
                                          gint n_press, gdouble x, gdouble y,
                                          gpointer user_data)
{
    GtkPopover *popover = GTK_POPOVER(user_data);
    GdkRectangle rect = { (int)x, (int)y, 1, 1 };

    (void)gesture;
    (void)n_press;

    gtk_popover_set_pointing_to(popover, &rect);
    gtk_popover_popup(popover);
}

/* Installs the right-click gesture that opens `popover` (already parented to
 * `widget`).  GTK4 delivers pointer events without the old event masks. */
static void context_menu_attach(GtkWidget *widget, GtkWidget *popover)
{
    GtkGesture *gesture = gtk_gesture_click_new();

    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture), GDK_BUTTON_SECONDARY);
    g_signal_connect(gesture, "pressed", G_CALLBACK(context_menu_popup_at_pointer), popover);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(gesture));
}

static void copy_details(void)
{
    g_autoptr(GString) out = g_string_new(NULL);
    GPtrArray *rows = shell->detail_view->values;
    for (guint i = 0; i < rows->len; i++) {
        AdwActionRow *row = g_ptr_array_index(rows, i);
        const char *title = adw_preferences_row_get_title(ADW_PREFERENCES_ROW(row));
        g_autofree char *value = plain_text(adw_action_row_get_subtitle(row));
        g_autofree char *key = plain_text(title);
        g_string_append_printf(out, "%s\t%s\n", key, value);
    }
    if (out->len) {
        gdk_clipboard_set_text(gtk_widget_get_clipboard(shell->window), out->str);
        shell_toast(_("Copied to clipboard"));
    }
}

void shell_copy_selection_to_clipboard(void)
{
    if (shell->view_type == SHELL_VIEW_DETAIL)
        copy_details();
    else
        copy_rows_to_clipboard(shell->info_tree->view, FALSE);
}

static void copy_action(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    if (data)
        copy_details();
    else
        copy_rows_to_clipboard(shell->info_tree->view, TRUE);
}

static void context_menu(GtkWidget *widget, gboolean detail)
{
    g_autoptr(GMenu) model = g_menu_new();
    if (detail) {
        g_menu_append(model, _("Copy All Text"), "win.copy-details");
    } else {
        g_menu_append(model, _("Copy Selected Row"), "win.copy");
        g_menu_append(model, _("Copy All Rows"), "win.copy-all");
    }
    GtkWidget *menu = gtk_popover_menu_new_from_model(G_MENU_MODEL(model));
    gtk_popover_set_has_arrow(GTK_POPOVER(menu), FALSE);
    gtk_widget_set_parent(menu, widget);
    context_menu_attach(widget, menu);
    g_object_set_data(G_OBJECT(widget), "context-menu", menu);
}

static void clear_details(void)
{
    GtkWidget *box = shell->detail_view->view;
    g_ptr_array_set_size(shell->detail_view->values, 0);
    GtkWidget *child = gtk_widget_get_first_child(box);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        if (!GTK_IS_POPOVER(child))
            gtk_box_remove(GTK_BOX(box), child);
        child = next;
    }
}

static DetailView *detail_view_new(void)
{
    DetailView *view = g_new0(DetailView, 1);
    view->values = g_ptr_array_new();
    view->scroll = gtk_scrolled_window_new();
    GtkWidget *clamp = adw_clamp_new();
    adw_clamp_set_maximum_size(ADW_CLAMP(clamp), 720);
    view->view = gtk_box_new(GTK_ORIENTATION_VERTICAL, 20);
    gtk_widget_set_margin_top(view->view, 16);
    gtk_widget_set_margin_bottom(view->view, 24);
    gtk_widget_set_margin_start(view->view, 16);
    gtk_widget_set_margin_end(view->view, 16);
    adw_clamp_set_child(ADW_CLAMP(clamp), view->view);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(view->scroll), clamp);
    context_menu(view->view, TRUE);
    return view;
}
static gboolean select_marked_or_first_item(gpointer data)
{
    GListModel *model = G_LIST_MODEL(shell->info_tree->sort);
    const guint n = g_list_model_get_n_items(model);
    guint i;
    guint first_row = GTK_INVALID_LIST_POSITION;

    for (i = 0; i < n; i++) {
        HiInfoRow *row = g_list_model_get_item(model, i);
        gboolean highlight;

        if (row == NULL)
            continue;
        if (first_row == GTK_INVALID_LIST_POSITION && !hi_info_row_is_group(row))
            first_row = i;
        highlight = key_is_highlighted(hi_info_row_get_data(row));
        g_object_unref(row);

        if (highlight) {
            if (i == 0)
                gtk_single_selection_set_selected(shell->info_tree->selection, i);
            else
                select_and_scroll_to_found_item(i);
            return FALSE;
        }
    }

    /* Never leave a group heading selected: it carries no data to show. */
    if (first_row != GTK_INVALID_LIST_POSITION)
        gtk_single_selection_set_selected(shell->info_tree->selection, first_row);

    return FALSE;
}

static void
check_for_updates(void)
{
    GKeyFile *key_file = g_key_file_new();

    gchar *conf_path = g_build_filename(g_get_user_config_dir(), "hardinfo2",
                                        "settings.ini", NULL);

    g_key_file_load_from_file(
        key_file, conf_path,
        G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS, NULL);

    gboolean setting = g_key_file_get_boolean(key_file, "Sync", "OnStartup", NULL);
    shell_action_set_active(HI_ACT_SYNC_STARTUP, setting);

    g_free(conf_path);
    g_key_file_free(key_file);

    if (setting) {
        sync_manager_update_on_startup();
    }
}

static void info_row_setup_plain(GtkSignalListItemFactory *factory,
                                 GtkListItem *list_item,
                                 gpointer user_data)
{
    GtkWidget *label = gtk_label_new(NULL);

    (void)factory;
    (void)user_data;

    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_label_set_use_markup(GTK_LABEL(label), TRUE);
    gtk_list_item_set_child(list_item, label);
}

static void info_row_bind_plain(GtkSignalListItemFactory *factory,
                                GtkListItem *list_item,
                                gpointer user_data)
{
    GObject *item = gtk_list_item_get_item(list_item);
    GtkWidget *label = gtk_list_item_get_child(list_item);
    const char *prop;

    (void)factory;

    if (!HI_IS_INFO_ROW(item) || hi_info_row_is_group(HI_INFO_ROW(item))) {
        g_object_set_data(G_OBJECT(label), "hardinfo-binding", NULL);
        gtk_label_set_text(GTK_LABEL(label), "");
        return;
    }

    switch (GPOINTER_TO_INT(user_data)) {
    case INFO_COL_EXTRA1:
        prop = "extra1";
        break;
    case INFO_COL_EXTRA2:
        prop = "extra2";
        break;
    default:
        prop = "value";
        break;
    }

    g_object_set_data_full(G_OBJECT(label), "hardinfo-binding",
                           g_object_bind_property(item, prop, label, "label",
                                                  G_BINDING_SYNC_CREATE),
                           (GDestroyNotify) g_object_unref);
}

static void info_row_unbind_plain(GtkSignalListItemFactory *factory,
                                  GtkListItem *list_item,
                                  gpointer user_data)
{
    (void)factory;
    (void)list_item;
    (void)user_data;

    g_object_set_data(G_OBJECT(gtk_list_item_get_child(list_item)),
                      "hardinfo-binding", NULL);
}

static void info_row_setup_name(GtkSignalListItemFactory *factory,
                                GtkListItem *list_item,
                                gpointer user_data)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *image = gtk_image_new();
    GtkWidget *label = gtk_label_new(NULL);

    (void)factory;
    (void)user_data;

    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_label_set_use_markup(GTK_LABEL(label), TRUE);
    gtk_widget_set_hexpand(label, TRUE);
    gtk_box_append(GTK_BOX(box), image);
    gtk_box_append(GTK_BOX(box), label);
    gtk_list_item_set_child(list_item, box);
    g_object_set_data(G_OBJECT(box), "hardinfo-icon", image);
}

static void info_row_bind_name(GtkSignalListItemFactory *factory,
                               GtkListItem *list_item,
                               gpointer user_data)
{
    GObject *item = gtk_list_item_get_item(list_item);
    GtkWidget *box = gtk_list_item_get_child(list_item);
    GtkWidget *image = g_object_get_data(G_OBJECT(box), "hardinfo-icon");
    GtkWidget *label = gtk_widget_get_last_child(box);

    (void)factory;
    (void)user_data;

    if (!HI_IS_INFO_ROW(item)) {
        gtk_image_set_from_paintable(GTK_IMAGE(image), NULL);
        gtk_label_set_text(GTK_LABEL(label), "");
        return;
    }

    /* A group heading is a row too: it shows its label in the name column, with
     * no icon and the group heading styling. */
    if (hi_info_row_is_group(HI_INFO_ROW(item))) {
        g_object_set_data(G_OBJECT(box), "hardinfo-binding", NULL);
        gtk_image_set_from_paintable(GTK_IMAGE(image), NULL);
        gtk_widget_add_css_class(label, "heading");
        gtk_label_set_text(GTK_LABEL(label), hi_info_row_get_name(HI_INFO_ROW(item)));
        return;
    }

    gtk_widget_remove_css_class(label, "heading");
    gtk_image_set_from_paintable(GTK_IMAGE(image), hi_info_row_get_icon(HI_INFO_ROW(item)));
    g_object_set_data_full(G_OBJECT(box), "hardinfo-binding",
                           g_object_bind_property(item, "name", label, "label",
                                                  G_BINDING_SYNC_CREATE),
                           (GDestroyNotify) g_object_unref);
}

static void info_row_unbind_name(GtkSignalListItemFactory *factory,
                                 GtkListItem *list_item,
                                 gpointer user_data)
{
    (void)factory;
    (void)list_item;
    (void)user_data;

    g_object_set_data(G_OBJECT(gtk_list_item_get_child(list_item)),
                      "hardinfo-binding", NULL);
}

static void progress_changed(HiInfoRow *row, GParamSpec *pspec, GtkProgressBar *bar)
{
    g_autofree char *text = plain_text(hi_info_row_get_value(row));
    gtk_progress_bar_set_text(bar, text);
    gtk_progress_bar_set_fraction(bar, CLAMP(hi_info_row_get_progress(row), 0, 1));
}

static void info_row_setup_progress(GtkSignalListItemFactory *factory, GtkListItem *li, gpointer data)
{
    GtkWidget *bar = gtk_progress_bar_new();
    gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(bar), TRUE);
    gtk_progress_bar_set_ellipsize(GTK_PROGRESS_BAR(bar), PANGO_ELLIPSIZE_END);
    gtk_list_item_set_child(li, bar);
}

static void info_row_bind_progress(GtkSignalListItemFactory *factory, GtkListItem *li, gpointer data)
{
    HiInfoRow *row = gtk_list_item_get_item(li);
    GtkWidget *bar = gtk_list_item_get_child(li);
    gtk_widget_set_visible(bar, !hi_info_row_is_group(row));
    if (hi_info_row_is_group(row))
        return;
    progress_changed(row, NULL, GTK_PROGRESS_BAR(bar));
    g_signal_connect(row, "notify::value", G_CALLBACK(progress_changed), bar);
    g_signal_connect(row, "notify::progress", G_CALLBACK(progress_changed), bar);
}

static void info_row_unbind_progress(GtkSignalListItemFactory *factory, GtkListItem *li, gpointer data)
{
    g_signal_handlers_disconnect_by_data(gtk_list_item_get_item(li), gtk_list_item_get_child(li));
}

/* Hiding the view during a rebuild keeps the column's cell list and the widget
 * tree in step, and saves a round of factory setup and teardown per rebuild: a
 * hidden view is what GTK calls "inert", so no factory runs while it is hidden.
 * Bracket every list rebuild with these two; they nest, and the thaw restores
 * whatever visibility the view had before the outermost freeze. */
static int info_tree_frozen = 0;
static gboolean info_tree_was_visible = FALSE;

static void info_tree_freeze(void)
{
    if (shell == NULL || shell->info_tree == NULL || shell->info_tree->view == NULL)
        return;

    if (info_tree_frozen++ == 0) {
        info_tree_was_visible = gtk_widget_get_visible(shell->info_tree->view);
        gtk_widget_set_visible(shell->info_tree->view, FALSE);
    }
}

static void info_tree_thaw(void)
{
    if (info_tree_frozen == 0)
        return;

    if (--info_tree_frozen == 0)
        gtk_widget_set_visible(shell->info_tree->view, info_tree_was_visible);
}

static void info_tree_set_headers_visible(gboolean visible)
{
    GtkWidget *strip;

    if (shell == NULL || shell->info_tree == NULL || shell->info_tree->view == NULL)
        return;

    /* GtkColumnView keeps its column headers in the first widget it owns. */
    strip = gtk_widget_get_first_child(shell->info_tree->view);
    if (strip != NULL)
        gtk_widget_set_visible(strip, visible);
}
/* Sets the vpaned divider to a fraction of the available height.  The paned is
 * often reconfigured before it has been allocated (a module's very first screen
 * is built from an idle), and gtk_widget_get_height() is then 0, which used to
 * park the handle at the very top.  Fall back to a one-shot tick callback that
 * waits for the first real allocation. */
static gboolean vpaned_fraction_tick(GtkWidget *widget,
                                     GdkFrameClock *frame_clock, gpointer data)
{
    gint height = gtk_widget_get_height(shell->vpaned);
    gint percent = GPOINTER_TO_INT(data);

    (void)widget;
    (void)frame_clock;
    if (height < 2)
        return G_SOURCE_REMOVE;

    gtk_paned_set_position(GTK_PANED(shell->vpaned), height * percent / 100);
    return G_SOURCE_REMOVE;
}

static void set_vpaned_fraction(gfloat fraction)
{
    gint height = gtk_widget_get_height(shell->vpaned);

    if (height >= 2) {
        gtk_paned_set_position(GTK_PANED(shell->vpaned),
                               (gint)(height * fraction));
        return;
    }

    gtk_widget_add_tick_callback(shell->vpaned, vpaned_fraction_tick,
                                 GINT_TO_POINTER((gint)(fraction * 100)), NULL);
}


static void set_view_type(ShellViewType view, gboolean reload)
{
    ShellViewType previous = shell->view_type;
    if ((guint)view >= SHELL_VIEW_N_VIEWS)
        view = SHELL_VIEW_NORMAL;
    shell->view_type = view;
    shell->normalize_percentage = TRUE;
    shell->_order_type = SHELL_ORDER_DESCENDING;

    gboolean graph = view == SHELL_VIEW_LOAD_GRAPH;
    gboolean dual = graph || view == SHELL_VIEW_DUAL || view == SHELL_VIEW_PROGRESS_DUAL;
    gboolean details = view == SHELL_VIEW_DETAIL;
    gboolean progress = view == SHELL_VIEW_PROGRESS || view == SHELL_VIEW_PROGRESS_DUAL;
    gtk_widget_set_visible(shell->info_tree->scroll, !details);
    gtk_widget_set_visible(shell->secondary, dual || details);
    if (graph && !shell->loadgraph) {
        shell->loadgraph = live_graph_new();
        gtk_stack_add_named(GTK_STACK(shell->secondary), shell->loadgraph, "graph");
    } else if (!graph && shell->loadgraph) {
        gtk_stack_remove(GTK_STACK(shell->secondary), shell->loadgraph);
        shell->loadgraph = NULL;
    }
    gtk_stack_set_visible_child_name(GTK_STACK(shell->secondary), graph ? "graph" : "details");
    if (dual && previous != view)
        set_vpaned_fraction(graph ? 0.65f : 0.5f);

    if (!reload) {
        gtk_column_view_column_set_visible(shell->info_tree->col_progress, progress);
        gtk_column_view_column_set_visible(shell->info_tree->col_value, !progress);
        gtk_column_view_column_set_visible(shell->info_tree->col_extra1, FALSE);
        gtk_column_view_column_set_visible(shell->info_tree->col_extra2, FALSE);
    }
    shell_action_set_enabled(HI_ACT_SEARCH, !details);
}
static void group_handle_special(GKeyFile *key_file,
                                 ShellModuleEntry *entry,
                                 const gchar *group,
                                 gchar **keys)
{
    if (!g_str_equal(group, "$ShellParam$")) {
        g_warning("Unknown parameter group: ``%s''", group);
        return;
    }

    gboolean headers_visible = FALSE;
    gint i;

    for (i = 0; keys[i]; i++) {
        gchar *key = keys[i];

        if (g_str_has_prefix(key, "UpdateInterval$")) {
            const char *field = strchr(key, '$');
            schedule_update(g_key_file_get_integer(key_file, group, key, NULL),
                            key_is_flagged(field) ? field : field + 1, FALSE, FALSE);
        } else if (g_str_equal(key, "NormalizePercentage")) {
            shell->normalize_percentage =
                g_key_file_get_boolean(key_file, group, key, NULL);
        } else if (g_str_equal(key, "ReloadInterval")) {
            gint ms;

            ms = g_key_file_get_integer(key_file, group, key, NULL);

            schedule_update(ms, NULL, TRUE, FALSE);
        } else if (g_str_equal(key, "RescanInterval")) {
            gint ms;

            ms = g_key_file_get_integer(key_file, group, key, NULL);

            schedule_update(ms, NULL, FALSE, TRUE);
        } else if (g_str_equal(key, "ShowColumnHeaders")) {
            headers_visible =
                g_key_file_get_boolean(key_file, group, key, NULL);
        } else if (g_str_has_prefix(key, "ColumnTitle$")) {
            GtkColumnViewColumn *column = NULL;
            gchar *value, *title = strchr(key, '$') + 1;

            value = g_key_file_get_value(key_file, group, key, NULL);

            if (g_str_equal(title, "Extra1")) {
                column = shell->info_tree->col_extra1;
            } else if (g_str_equal(title, "Extra2")) {
                column = shell->info_tree->col_extra2;
            } else if (g_str_equal(title, "Value")) {
                column = shell->info_tree->col_value;
            } else if (g_str_equal(title, "TextValue")) {
                column = shell->info_tree->col_textvalue;
            } else if (g_str_equal(title, "Progress")) {
                column = shell->info_tree->col_progress;
            }

            if (column) {
                gtk_column_view_column_set_title(column, value);
                gtk_column_view_column_set_visible(column, TRUE);
            }

            g_free(value);
        } else if (g_str_equal(key, "OrderType")) {
            shell->_order_type =
                g_key_file_get_integer(key_file, group, key, NULL);
        } else if (g_str_has_prefix(key, "NaturalSort$")) {
            gchar *col_name = g_utf8_strchr(key, -1, '$') + 1;

            if (g_str_equal(col_name, "TextValue"))
                shell->info_tree->natural_sort_columns |= (1 << INFO_COL_NAME);
            else if (g_str_equal(col_name, "Value"))
                shell->info_tree->natural_sort_columns |= (1 << INFO_COL_VALUE);
            else if (g_str_equal(col_name, "Extra1"))
                shell->info_tree->natural_sort_columns |= (1 << INFO_COL_EXTRA1);
            else if (g_str_equal(col_name, "Extra2"))
                shell->info_tree->natural_sort_columns |= (1 << INFO_COL_EXTRA2);
            /* natural sort on progress view is unavailable */
        } else if (g_str_has_prefix(key, "NoSort$")) {
            gchar *col_name = g_utf8_strchr(key, -1, '$') + 1;

            if (g_str_equal(col_name, "TextValue"))
                shell->info_tree->nosort_columns |= (1 << INFO_COL_NAME);
            else if (g_str_equal(col_name, "Value"))
                shell->info_tree->nosort_columns |= (1 << INFO_COL_VALUE);
            else if (g_str_equal(col_name, "Extra1"))
                shell->info_tree->nosort_columns |= (1 << INFO_COL_EXTRA1);
            else if (g_str_equal(col_name, "Extra2"))
                shell->info_tree->nosort_columns |= (1 << INFO_COL_EXTRA2);
            else if (g_str_equal(col_name, "Progress"))
                shell->info_tree->nosort_columns |= (1 << INFO_COL_PROGRESS);
        } else if (g_str_has_prefix(key, "DefaultSort$")) {
            const gchar *col_name = g_utf8_strchr(key, -1, '$') + 1;
            gchar *value = g_key_file_get_value(key_file, group, key, NULL);
            gint cid = -1;

            if (g_str_equal(col_name, "TextValue"))
                cid = INFO_COL_NAME;
            else if (g_str_equal(col_name, "Value"))
                cid = INFO_COL_VALUE;
            else if (g_str_equal(col_name, "Extra1"))
                cid = INFO_COL_EXTRA1;
            else if (g_str_equal(col_name, "Extra2"))
                cid = INFO_COL_EXTRA2;
            else if (g_str_equal(col_name, "Progress"))
                cid = INFO_COL_PROGRESS;
            if (cid > -1 && value) {
                shell->info_tree->default_sort_column = cid;
                shell->info_tree->default_sort_order =
                    (g_str_equal(value, "desc") || g_str_equal(value, "descending"))
                    ? GTK_SORT_DESCENDING : GTK_SORT_ASCENDING;
            }
            g_free(value);
        } else if (g_str_has_prefix(key, "DateSort$")) {
            gchar *col_name = g_utf8_strchr(key, -1, '$') + 1;

            /* date sort only makes sense on the name column */
            if (g_str_equal(col_name, "TextValue"))
                shell->info_tree->date_sort_columns |= (1 << INFO_COL_NAME);
        } else if (g_str_has_prefix(key, "Icon$")) {
            struct UpdateTableItem *item;

            const gchar *ikey = g_utf8_strchr(key, -1, '$');
            gchar *tag = NULL, *name = NULL;
            key_get_components(ikey, NULL, &tag, &name, NULL, NULL);

            item = g_hash_table_lookup(update_tbl, tag ? tag : name);
            g_free(name);
            g_free(tag);

            if (item && item->row) {
                gboolean large = FALSE;
                gchar *file = g_key_file_get_value(key_file, group, key, NULL);

                if (g_str_has_prefix(file, "LARGE")) {
                    large = TRUE;
                    file = strreplace(file, "LARGE", "");
                }

                GdkPaintable *paintable =
                    icon_cache_get_paintable_at_size(file,
                                                     large ? -1 : 22,
                                                     large ? 33 : 22);
                if (paintable) {
                    hi_info_row_set_icon(item->row, paintable);
                    g_object_unref(paintable);
                }

                g_free(file);
            }
        }
    }

    info_tree_set_headers_visible(headers_visible);
}

static void group_handle_normal(GKeyFile *key_file,
                                GPtrArray *rows,
                                const gchar *group,
                                gchar **keys,
                                gsize ngroups)
{
    ShellInfoTree *info = shell->info_tree;
    gchar *group_label;
    gint i;
    gint group_index = 0;

    /* Every row carries its group index so the sorter can keep a group's rows
     * together.  A lone group needs no heading at all. */
    if (ngroups > 1)
        group_index = ++info->next_group_index;

    group_label = g_strdup(group);
    strend(group_label, '#');

    /* With more than one group, the heading is an ordinary row appended before
     * its fields; the group sorter compares the index first and the sort model
     * is stable, so it stays on top of its own block. */
    if (group_index > 0) {
        HiInfoRow *hrow = hi_info_row_new_group(group_label, group_index);

        g_ptr_array_add(rows, hrow);
    }

    g_key_file_set_list_separator(key_file, '|');

    for (i = 0; keys[i]; i++) {
        gchar *key = keys[i];
        gchar **values;
        gsize vcount = 0;
        gchar *flags = NULL, *tag = NULL, *name = NULL, *label = NULL;
        HiInfoRow *row;
        struct UpdateTableItem *item;

        values = g_key_file_get_string_list(key_file, group, key, &vcount, NULL);
        if (!vcount) {
            /* Check for empty value */
            g_strfreev(values);
            values = g_new0(gchar*, 2);
            values[0] = g_key_file_get_string(key_file, group, key, NULL);
            if (values[0]) {
                vcount = 1;
            } else {
                g_strfreev(values);
                continue;
            }
        }

        key_get_components(key, &flags, &tag, &name, &label, NULL);

        if (flags) {
            /* name was formerly used where label is here */
            row = hi_info_row_new(label, values[0], flags, NULL,
                                  group_index);
        } else {
            row = hi_info_row_new(key, values[0], NULL, NULL,
                                  group_index);
        }

        if (vcount > 1)
            hi_info_row_set_extra1(row, values[1]);
        if (vcount > 2)
            hi_info_row_set_extra2(row, values[2]);

        g_ptr_array_add(rows, row);

        item = g_new0(struct UpdateTableItem, 1);
        item->row = g_object_ref(row);
        if (flags) {
            g_hash_table_insert(update_tbl, tag, item);
            g_free(name);
        } else {
            g_hash_table_insert(update_tbl, name, item);
            g_free(tag);
        }
        g_free(flags);
        g_free(label);

        g_strfreev(values);
    }

    g_free(group_label);
}

static void update_progress()
{
    GListStore *rows = shell->info_tree->rows;
    const guint n = g_list_model_get_n_items(G_LIST_MODEL(rows));
    gdouble maxv = INT_MIN, minv = INT_MAX, coeff, cur;
    guint i;

    if (n == 0)
	return;

    /* finds the maximum value */
    if (shell->normalize_percentage) {
	for (i = 0; i < n; i++) {
	    HiInfoRow *row = g_list_model_get_item(G_LIST_MODEL(rows), i);

	    if (hi_info_row_is_group(row)) {
		g_object_unref(row);
		continue;
	    }

	    cur = atof(hi_info_row_get_value(row));

	    if (cur > maxv)
		maxv = cur;
	    if (cur < minv)
		minv = cur;

	    g_object_unref(row);
	}

	if (maxv - minv < 0.001)
	    maxv += 1.0f;
    } else {
	minv = 1.0f;
	maxv = 100.0f;
    }

    coeff = (100.0f - 1.0f) / (maxv - minv);

    /* fix the maximum relative percentage */
    for (i = 0; i < n; i++) {
	HiInfoRow *row = g_list_model_get_item(G_LIST_MODEL(rows), i);
	const gchar *value;
	const gchar *space;
	gchar formatted[128];
	gdouble pct;

	if (hi_info_row_is_group(row)) {
	    g_object_unref(row);
	    continue;
	}

	value = hi_info_row_get_value(row);
	space = g_utf8_strchr(value, -1, ' ');

	cur = atof(value);
	pct = coeff * (cur - minv) + 1.0f;
	if (shell->_order_type == SHELL_ORDER_ASCENDING)
	    pct = 100.0 - pct;
	pct = ceil(pct);

	if (space)
	    snprintf(formatted, sizeof(formatted), "%.2f%s", cur, space);
	else
	    snprintf(formatted, sizeof(formatted), "%.2f", cur);

	hi_info_row_set_progress(row, pct / 100.0);
	hi_info_row_set_value(row, strreplace_chr(formatted, ',', '.'));

	g_object_unref(row);
    }
}

static void module_selected_show_info_list(GKeyFile *key_file,
                                           ShellModuleEntry *entry,
                                           gchar **groups,
                                           gsize ngroups,
                                           gboolean reload)
{
    ShellInfoTree *info = shell->info_tree;
    GtkColumnViewColumn *cols[INFO_N_COLS];
    GtkSorter *sorter;
    static const gint col_ids[4] = {
        INFO_COL_NAME, INFO_COL_VALUE, INFO_COL_EXTRA1, INFO_COL_EXTRA2
    };
    gint i;
    guint x;

    info->natural_sort_columns = 0;
    info->nosort_columns = 0;
    info->date_sort_columns = 0;
    info->default_sort_column = -1;
    info->default_sort_order = GTK_SORT_ASCENDING;
    info->next_group_index = 0;

    /* Sorting stays off while the rows are being added: one sort at the end is
     * all it takes. */
    gtk_sort_list_model_set_sorter(info->sort, NULL);
    info_tree_set_headers_visible(FALSE);
    g_autoptr(GPtrArray) rows = g_ptr_array_new_with_free_func(g_object_unref);
    for (i = 0; groups[i]; i++) {
        if (key_is_flagged(groups[i]))
            continue;
        g_auto(GStrv) keys = g_key_file_get_keys(key_file, groups[i], NULL, NULL);
        group_handle_normal(key_file, rows, groups[i], keys, ngroups);
    }
    /* Icon metadata refers to rows by tag, even in files with parameters first. */
    g_auto(GStrv) settings = g_key_file_get_keys(key_file, "$ShellParam$", NULL, NULL);
    if (settings)
        group_handle_special(key_file, entry, "$ShellParam$", settings);
    g_list_store_splice(info->rows, 0, g_list_model_get_n_items(G_LIST_MODEL(info->rows)),
                        rows->pdata, rows->len);

    cols[INFO_COL_NAME] = info->col_textvalue;
    cols[INFO_COL_VALUE] = info->col_value;
    cols[INFO_COL_DATA] = NULL;
    cols[INFO_COL_PROGRESS] = info->col_progress;
    cols[INFO_COL_EXTRA1] = info->col_extra1;
    cols[INFO_COL_EXTRA2] = info->col_extra2;

    /* Sorters go on before the view is told which column is active: the view
     * keeps a copy of the sorter it finds at that moment. */
    for (x = 0; x < G_N_ELEMENTS(col_ids); x++) {
        const gint col = col_ids[x];

        sorter = NULL;
        if (!(info->nosort_columns & (1u << col))) {
            if ((info->date_sort_columns & (1u << col)) && col == INFO_COL_NAME)
                sorter = GTK_SORTER(gtk_custom_sorter_new(
                    info_row_date_compare, GINT_TO_POINTER(col), NULL));
            else if (info->natural_sort_columns & (1u << col))
                sorter = GTK_SORTER(gtk_custom_sorter_new(
                    info_row_natural_compare, GINT_TO_POINTER(col), NULL));
            else
                sorter = GTK_SORTER(gtk_custom_sorter_new(
                    info_row_strcmp, GINT_TO_POINTER(col), NULL));
        }

        gtk_column_view_column_set_sorter(cols[col], sorter);
        g_clear_object(&sorter);
    }

    sorter = (info->nosort_columns & (1u << INFO_COL_PROGRESS))
             ? NULL
             : GTK_SORTER(gtk_custom_sorter_new(info_row_progress_compare, NULL, NULL));
    gtk_column_view_column_set_sorter(info->col_progress, sorter);
    g_clear_object(&sorter);

    if (!reload) {
        GtkColumnViewColumn *sort_col = NULL;
        GtkSortType sort_order = GTK_SORT_ASCENDING;

        if (info->default_sort_column > -1) {
            sort_col = cols[info->default_sort_column];
            sort_order = info->default_sort_order;
        } else if (shell->view_type == SHELL_VIEW_PROGRESS ||
                   shell->view_type == SHELL_VIEW_PROGRESS_DUAL) {
            sort_col = info->col_progress;
            sort_order = GTK_SORT_DESCENDING;
        } else if (shell->view_type != SHELL_VIEW_NORMAL) {
            sort_col = info->col_textvalue;
            sort_order = GTK_SORT_ASCENDING;
        }

        if (sort_col != NULL &&
            gtk_column_view_column_get_sorter(sort_col) != NULL)
            gtk_column_view_sort_by_column(GTK_COLUMN_VIEW(info->view),
                                           sort_col, sort_order);
    }

    g_autoptr(GtkSorter) multi = info_tree_new_sorter(info);
    gtk_sort_list_model_set_sorter(info->sort, multi);
}

static gchar *vendor_info_markup(const Vendor *v) {
    if (!v) return NULL;
    gchar *ven_mt = NULL;
    gchar *full_link = NULL, *p = NULL;
    gchar *ven_tag = v->name_short ? g_strdup(v->name_short) : g_strdup(v->name);
    tag_vendor(&ven_tag, 0, ven_tag, v->ansi_color, FMT_OPT_PANGO);
    //if (v->name_short)
    //    ven_mt = appf(ven_mt, "\n", "%s", v->name);
    ven_mt = appf(ven_mt, "\n", "%s", ven_tag);
    if (v->url) {
        if (!g_str_has_prefix(v->url, "http") )
            full_link = g_strdup_printf("http://%s", v->url);
        ven_mt = appf(ven_mt, "\n", "<b>%s:</b> <a href=\"%s\">%s</a>", _("URL"), full_link ? full_link : v->url, v->url);
        g_free(full_link);
        full_link = NULL;
    }
    if (v->url_support) {
        if (!g_str_has_prefix(v->url_support, "http") )
            full_link = g_strdup_printf("http://%s", v->url_support);
        ven_mt = appf(ven_mt, "\n", "<b>%s:</b> <a href=\"%s\">%s</a>", _("Support URL"), full_link ? full_link : v->url_support, v->url_support);
        g_free(full_link);
        full_link = NULL;
    }
    if (v->wikipedia) {
        /* sending the title to wikipedia.com/wiki will autmatically handle the language and section parts,
         * but perhaps that shouldn't be relied on so much? */
        full_link = g_strdup_printf("http://wikipedia.com/wiki/%s", v->wikipedia);
        for(p = full_link; *p; p++) {
            if (*p == ' ') *p = '_';
        }
        ven_mt = appf(ven_mt, "\n", "<b>%s:</b> <a href=\"%s\">%s</a>", _("Wikipedia"), full_link ? full_link : v->wikipedia, v->wikipedia);
        g_free(full_link);
        full_link = NULL;
    }
    g_free(ven_tag);
    return ven_mt;
}

static ShellInfoTree *info_tree_new(void)
{
    ShellInfoTree *info = g_new0(ShellInfoTree, 1);
    GtkListItemFactory *factory;

    info->rows = g_list_store_new(HI_TYPE_INFO_ROW);
    info->sort = GTK_SORT_LIST_MODEL(
        gtk_sort_list_model_new(G_LIST_MODEL(info->rows), NULL));

    info->selection = GTK_SINGLE_SELECTION(
        gtk_single_selection_new(G_LIST_MODEL(info->sort)));
    gtk_single_selection_set_can_unselect(info->selection, TRUE);
    gtk_single_selection_set_autoselect(info->selection, FALSE);

    info->view = gtk_column_view_new(GTK_SELECTION_MODEL(info->selection));
    g_autoptr(GtkSorter) multi = info_tree_new_sorter(info);
    gtk_sort_list_model_set_sorter(info->sort, multi);
    gtk_column_view_set_reorderable(GTK_COLUMN_VIEW(info->view), FALSE);
    gtk_column_view_set_show_row_separators(GTK_COLUMN_VIEW(info->view), TRUE);
    /* single-click-activate is deliberately left off: GTK also selects a row
     * when the pointer merely enters it, which made the list follow the mouse.
     * A plain click still selects (and a double click activates). */
    gtk_column_view_set_tab_behavior(GTK_COLUMN_VIEW(info->view),
                                     GTK_LIST_TAB_ITEM);

    factory = gtk_signal_list_item_factory_new();
    g_signal_connect(factory, "setup", G_CALLBACK(info_row_setup_progress), NULL);
    g_signal_connect(factory, "bind", G_CALLBACK(info_row_bind_progress), NULL);
    g_signal_connect(factory, "unbind", G_CALLBACK(info_row_unbind_progress), NULL);
    info->col_progress = gtk_column_view_column_new(_("Progress"), factory);
    gtk_column_view_column_set_fixed_width(info->col_progress, 170);
    gtk_column_view_column_set_visible(info->col_progress, FALSE);
    gtk_column_view_append_column(GTK_COLUMN_VIEW(info->view), info->col_progress);
    g_object_unref(info->col_progress);

    factory = gtk_signal_list_item_factory_new();
    g_signal_connect(factory, "setup", G_CALLBACK(info_row_setup_name), NULL);
    g_signal_connect(factory, "bind", G_CALLBACK(info_row_bind_name), NULL);
    g_signal_connect(factory, "unbind", G_CALLBACK(info_row_unbind_name), NULL);
    info->col_textvalue = gtk_column_view_column_new(_("Name"), factory);
    gtk_column_view_column_set_expand(info->col_textvalue, TRUE);
    gtk_column_view_append_column(GTK_COLUMN_VIEW(info->view), info->col_textvalue);
    g_object_unref(info->col_textvalue);

    factory = gtk_signal_list_item_factory_new();
    g_signal_connect(factory, "setup", G_CALLBACK(info_row_setup_plain), NULL);
    g_signal_connect(factory, "bind", G_CALLBACK(info_row_bind_plain),
                     GINT_TO_POINTER(INFO_COL_EXTRA1));
    g_signal_connect(factory, "unbind", G_CALLBACK(info_row_unbind_plain),
                     GINT_TO_POINTER(INFO_COL_EXTRA1));
    info->col_extra1 = gtk_column_view_column_new(_("Extra1"), factory);
    gtk_column_view_column_set_visible(info->col_extra1, FALSE);
    gtk_column_view_append_column(GTK_COLUMN_VIEW(info->view), info->col_extra1);
    g_object_unref(info->col_extra1);

    factory = gtk_signal_list_item_factory_new();
    g_signal_connect(factory, "setup", G_CALLBACK(info_row_setup_plain), NULL);
    g_signal_connect(factory, "bind", G_CALLBACK(info_row_bind_plain),
                     GINT_TO_POINTER(INFO_COL_EXTRA2));
    g_signal_connect(factory, "unbind", G_CALLBACK(info_row_unbind_plain),
                     GINT_TO_POINTER(INFO_COL_EXTRA2));
    info->col_extra2 = gtk_column_view_column_new(_("Extra2"), factory);
    gtk_column_view_column_set_visible(info->col_extra2, FALSE);
    gtk_column_view_append_column(GTK_COLUMN_VIEW(info->view), info->col_extra2);
    g_object_unref(info->col_extra2);

    factory = gtk_signal_list_item_factory_new();
    g_signal_connect(factory, "setup", G_CALLBACK(info_row_setup_plain), NULL);
    g_signal_connect(factory, "bind", G_CALLBACK(info_row_bind_plain),
                     GINT_TO_POINTER(INFO_COL_VALUE));
    g_signal_connect(factory, "unbind", G_CALLBACK(info_row_unbind_plain),
                     GINT_TO_POINTER(INFO_COL_VALUE));
    info->col_value = gtk_column_view_column_new(_("Value"), factory);
    gtk_column_view_append_column(GTK_COLUMN_VIEW(info->view), info->col_value);
    g_object_unref(info->col_value);

    g_signal_connect(G_OBJECT(info->selection), "notify::selected",
                     G_CALLBACK(info_selected), info);

    /* enable right-click context menu for info tree */
    context_menu(info->view, FALSE);

    info->scroll = gtk_scrolled_window_new();
    gtk_widget_add_css_class(info->view, "data-table");
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(info->scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_ALWAYS);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(info->scroll), info->view);

    info->natural_sort_columns = 0;
    info->nosort_columns = 0;
    info->date_sort_columns = 0;
    info->next_group_index = 0;
    info->default_sort_column = -1;
    info->default_sort_order = GTK_SORT_ASCENDING;

    info_tree_set_headers_visible(FALSE);

    return info;
}

static AdwPreferencesGroup *add_group(const char *title)
{
    GtkWidget *group = adw_preferences_group_new();
    g_autofree char *escaped = g_markup_escape_text(title, -1);
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(group), escaped);
    gtk_box_append(GTK_BOX(shell->detail_view->view), group);
    return ADW_PREFERENCES_GROUP(group);
}

static GtkWidget *add_value(AdwPreferencesGroup *group, const char *title,
                            const char *value, const char *icon)
{
    GtkWidget *row = adw_action_row_new();
    g_autofree char *label = safe_markup(title);
    g_autofree char *subtitle = safe_markup(value && *value ? value : _("Unavailable"));
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), label);
    adw_action_row_set_subtitle(ADW_ACTION_ROW(row), subtitle);
    adw_action_row_set_subtitle_selectable(ADW_ACTION_ROW(row), TRUE);
    if (icon)
        adw_action_row_add_prefix(ADW_ACTION_ROW(row), gtk_image_new_from_icon_name(icon));
    adw_preferences_group_add(group, row);
    g_ptr_array_add(shell->detail_view->values, row);
    return row;
}

static void show_details(GKeyFile *file, ShellModuleEntry *entry)
{
    clear_details();
    g_auto(GStrv) groups = g_key_file_get_groups(file, NULL);
    for (guint i = 0; groups[i]; i++) {
        g_auto(GStrv) keys = g_key_file_get_keys(file, groups[i], NULL, NULL);
        if (groups[i][0] == '$') {
            if (entry)
                group_handle_special(file, entry, groups[i], keys);
            continue;
        }
        g_autofree char *heading = g_strdup(groups[i]);
        strend(heading, '#');
        AdwPreferencesGroup *group = add_group(heading);
        for (guint j = 0; keys && keys[j]; j++) {
            g_autofree char *name = NULL, *tag = NULL, *flags = NULL, *label = NULL;
            key_get_components(keys[j], &flags, &tag, &name, &label, NULL);
            g_autofree char *value = g_key_file_get_string(file, groups[i], keys[j], NULL);
            GtkWidget *row = add_value(group, label, value, NULL);
            if (entry) {
                struct UpdateTableItem *item = g_new0(struct UpdateTableItem, 1);
                item->widget = g_object_ref(row);
                g_hash_table_replace(update_tbl, g_strdup(tag ? tag : name), item);
            }
        }
    }
}

/* All fields for an interval share one source and at most one outstanding
 * request. The worker only sees the entry and field names, never row widgets. */
typedef struct {
    guint source, interval;
    gboolean rescan, reload, pending;
    GPtrArray *keys;
} Tick;

typedef struct {
    ShellModuleEntry *entry;
    Tick *tick;
    gboolean rescan;
    GPtrArray *keys, *values;
} FieldBatch;

static GList *ticks;

static void tick_free(gpointer data)
{
    Tick *tick = data;
    g_clear_handle_id(&tick->source, g_source_remove);
    g_ptr_array_unref(tick->keys);
    g_free(tick);
}

static void clear_updates(void)
{
    g_list_free_full(ticks, tick_free);
    ticks = NULL;
    g_hash_table_remove_all(update_tbl);
}

static void read_fields(gpointer data)
{
    FieldBatch *batch = data;
    if (batch->rescan)
        module_entry_reload(batch->entry);
    for (guint i = 0; i < batch->keys->len; i++) {
        char *key = g_ptr_array_index(batch->keys, i);
        g_ptr_array_add(batch->values, module_entry_get_field(batch->entry, key));
    }
}

static void apply_fields(gpointer data)
{
    FieldBatch *batch = data;
    batch->tick->pending = FALSE;
    for (guint i = 0; i < batch->keys->len; i++) {
        const char *key = g_ptr_array_index(batch->keys, i);
        const char *value = g_ptr_array_index(batch->values, i);
        g_autofree char *tag = key_mi_tag(key);
        struct UpdateTableItem *item = g_hash_table_lookup(update_tbl, tag ? tag : key);
        if (!item || !value)
            continue;
        g_autofree char *markup = safe_markup(value);
        if (item->row) {
            if (shell->loadgraph && item->row == gtk_single_selection_get_selected_item(shell->info_tree->selection))
                live_graph_push(shell->loadgraph, value);
            hi_info_row_set_value(item->row, markup);
        } else {
            adw_action_row_set_subtitle(ADW_ACTION_ROW(item->widget), markup);
        }
    }
}

static void batch_free(gpointer data)
{
    FieldBatch *batch = data;
    g_ptr_array_unref(batch->values);
    g_ptr_array_unref(batch->keys);
    g_free(batch);
}

/* A minimized window can still be mapped. Suspending the sources also
 * avoids waking the main loop just to test visibility at each interval. */
static gboolean page_visible(void)
{
    if (shell->closing || !gtk_widget_get_mapped(shell->pages))
        return FALSE;
    GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(shell->window));
    return GDK_IS_TOPLEVEL(surface) &&
        !(gdk_toplevel_get_state(GDK_TOPLEVEL(surface)) &
          (GDK_TOPLEVEL_STATE_MINIMIZED | GDK_TOPLEVEL_STATE_SUSPENDED));
}

static gboolean tick_cb(gpointer data)
{
    Tick *tick = data;
    if (shell->closing || shell->loading || tick->pending ||
        !page_visible() || shell->benchmark)
        return G_SOURCE_CONTINUE;
    if (tick->reload) {
        /* load_page() drops every tick through clear_updates(); clear first so a
         * tick that survives a closing shell does not reload on its next tick. */
        tick->reload = FALSE;
        tick->source = 0;
        load_page(TRUE, TRUE);
        return G_SOURCE_REMOVE;
    }
    tick->pending = TRUE;
    FieldBatch *batch = g_new0(FieldBatch, 1);
    batch->tick = tick;
    batch->rescan = tick->rescan;
    batch->entry = shell->selected;
    batch->keys = g_ptr_array_ref(tick->keys);
    batch->values = g_ptr_array_new_with_free_func(g_free);
    shell_queue(shell->page_cancel, read_fields, apply_fields, batch, batch_free);
    /* One-shot: the batch just dispatched is the one that owes the rescan, so a
     * later tick of this interval reads fields again until a module asks for a
     * rescan. A request made while the batch is in flight stays pending. */
    tick->rescan = FALSE;
    return G_SOURCE_CONTINUE;
}

static void update_visibility(GtkWidget *pages)
{
    gboolean active = page_visible();
    for (GList *l = ticks; l; l = l->next) {
        Tick *tick = l->data;
        if (!active) {
            g_clear_handle_id(&tick->source, g_source_remove);
        } else if (!tick->source) {
            tick->source = g_timeout_add(tick->interval, tick_cb, tick);
            /* Dispatch after this loop. A reload can free the whole list. */
            GSource *source = g_main_context_find_source_by_id(NULL, tick->source);
            g_source_set_ready_time(source, 0);
        }
    }
}

static void watch_visibility(GtkWidget *window, gpointer pages)
{
    GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(window));
    g_signal_connect_object(surface, "notify::state", G_CALLBACK(update_visibility),
                            G_OBJECT(pages), G_CONNECT_SWAPPED);
}

static void schedule_update(guint ms, const char *key, gboolean reload, gboolean rescan)
{
    if (!ms || !shell->selected)
        return;
    Tick *tick = NULL;
    for (GList *l = ticks; l; l = l->next) {
        Tick *other = l->data;
        if (ms == other->interval)
            tick = other;
    }
    if (!tick) {
        tick = g_new0(Tick, 1);
        tick->interval = ms;
        tick->keys = g_ptr_array_new_with_free_func(g_free);
        if (page_visible())
            tick->source = g_timeout_add(ms, tick_cb, tick);
        ticks = g_list_prepend(ticks, tick);
    }
    tick->rescan |= rescan;
    tick->reload |= reload;
    if (key) {
        /* A page that registers the same field twice must not read it twice per
         * tick, so keep the key list of an interval free of duplicates. */
        gboolean known = FALSE;
        for (guint i = 0; i < tick->keys->len && !known; i++)
            known = !g_strcmp0(g_ptr_array_index(tick->keys, i), key);
        if (!known)
            g_ptr_array_add(tick->keys, g_strdup(key));
    }
}

typedef struct {
    ShellModuleEntry *entry;
    gboolean refresh, periodic;
    char *tag, *note;
    char *overview[6];
    GKeyFile *file;
    char *error;
} Page;

static void free_page(gpointer data)
{
    Page *page = data;
    g_free(page->tag);
    g_free(page->note);
    g_free(page->error);
    for (guint i = 0; i < G_N_ELEMENTS(page->overview); i++)
        g_free(page->overview[i]);
    g_clear_pointer(&page->file, g_key_file_unref);
    g_free(page);
}

static void scan_page(gpointer data)
{
    Page *page = data;
    ShellModuleEntry *entry = page->entry;
    if (!entry) {
        const char *methods[] = {"computer::getOS", "computer::getOSKernel",
            "devices::getProcessorName", "computer::getMemoryDesc",
            "devices::getGPUList", "devices::getStorageDevicesSimple"};
        for (guint i = 0; i < G_N_ELEMENTS(methods); i++) {
            page->overview[i] = module_call_method((char *)methods[i]);
            if (page->overview[i])
                g_strstrip(page->overview[i]);
        }
        return;
    }
    g_autofree char *raw = NULL;
    if (page->tag) {
        raw = module_entry_get_moreinfo(entry, page->tag);
    } else {
        if (!(entry->flags & MODULE_FLAG_BENCHMARK)) {
            if (page->refresh)
                module_entry_reload(entry);
            else
                module_entry_scan(entry);
        }
        raw = module_entry_function(entry);
        page->note = g_strdup(module_entry_get_note(entry));
    }

    page->file = g_key_file_new();
    g_autoptr(GError) error = NULL;
    if (!raw || !g_key_file_load_from_data(page->file, raw, -1, G_KEY_FILE_NONE, &error)) {
        page->error = g_strdup(error ? error->message : _("No information available"));
        return;
    }
    /* Resolve initial values while the same worker still owns this scan. */
    g_auto(GStrv) groups = g_key_file_get_groups(page->file, NULL);
    for (guint i = 0; groups[i]; i++) {
        if (groups[i][0] == '$')
            continue;
        g_auto(GStrv) keys = g_key_file_get_keys(page->file, groups[i], NULL, NULL);
        for (guint j = 0; keys && keys[j]; j++) {
            g_autofree char *value = g_key_file_get_string(page->file, groups[i], keys[j], NULL);
            if (!page->tag && entry->fieldfunc && !g_strcmp0(value, "...")) {
                g_free(value);
                value = entry->fieldfunc(keys[j]);
                g_key_file_set_string(page->file, groups[i], keys[j], value ? value : "");
            }
            if (value && (page->tag || g_key_file_get_integer(page->file, "$ShellParam$", "ViewType", NULL) == SHELL_VIEW_DETAIL) && key_value_has_vendor_string(keys[j])) {
                g_autofree char *vendor = vendor_info_markup(vendor_match(value, NULL));
                if (vendor) {
                    g_autofree char *combined = g_strconcat(value, "\n", vendor, NULL);
                    g_key_file_set_string(page->file, groups[i], keys[j], combined);
                }
            }
        }
    }
}

static void show_overview(Page *page)
{
    GtkWidget *box = shell->detail_view->view;
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    GtkWidget *icon = gtk_image_new_from_icon_name(HI_APP_ID);
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 64);
    gtk_box_append(GTK_BOX(header), icon);
    GtkWidget *labels = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_valign(labels, GTK_ALIGN_CENTER);
    GtkWidget *name = gtk_label_new(g_get_host_name());
    gtk_widget_add_css_class(name, "title-1");
    gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(name), 0);
    gtk_box_append(GTK_BOX(labels), name);
    GtkWidget *subtitle = gtk_label_new(_("System Overview"));
    gtk_widget_add_css_class(subtitle, "dim-label");
    gtk_label_set_xalign(GTK_LABEL(subtitle), 0);
    gtk_box_append(GTK_BOX(labels), subtitle);
    gtk_box_append(GTK_BOX(header), labels);
    gtk_box_append(GTK_BOX(box), header);
    AdwPreferencesGroup *hardware = add_group(_("Hardware"));
    add_value(hardware, _("Processor"), page->overview[2], "system-run-symbolic");
    add_value(hardware, _("Memory"), page->overview[3], "drive-multidisk-symbolic");
    add_value(hardware, _("Graphics"), page->overview[4], "video-display-symbolic");
    add_value(hardware, _("Storage"), page->overview[5], "drive-harddisk-symbolic");
    AdwPreferencesGroup *system = add_group(_("Software"));
    add_value(system, _("Operating System"), page->overview[0], "computer-symbolic");
    add_value(system, _("Kernel"), page->overview[1], "utilities-terminal-symbolic");
}

static void detail_ready(gpointer data)
{
    Page *page = data;
    if (!page->error)
        show_details(page->file, NULL);
}

static void request_detail(const char *tag)
{
    g_cancellable_cancel(shell->detail_cancel);
    g_clear_object(&shell->detail_cancel);
    clear_details();
    if (!tag || !*tag || !shell->selected || !shell->selected->morefunc)
        return;
    shell->detail_cancel = g_cancellable_new();
    Page *page = g_new0(Page, 1);
    page->tag = g_strdup(tag);
    page->entry = shell->selected;
    shell_queue(shell->detail_cancel, scan_page, detail_ready, page, free_page);
}

static void info_selected(GObject *selection, GParamSpec *pspec, gpointer data)
{
    if (shell->loading || shell->closing)
        return;
    if (shell->loadgraph)
        live_graph_clear(shell->loadgraph);
    if (shell->view_type != SHELL_VIEW_DUAL && shell->view_type != SHELL_VIEW_PROGRESS_DUAL)
        return;
    HiInfoRow *row = gtk_single_selection_get_selected_item(shell->info_tree->selection);
    g_autofree char *tag = row ? key_mi_tag(hi_info_row_get_data(row)) : NULL;
    request_detail(tag);
}

static void page_ready(gpointer data)
{
    Page *page = data;
    ShellInfoTree *info = shell->info_tree;
    HiInfoRow *selected = gtk_single_selection_get_selected_item(info->selection);
    g_autofree char *name = selected ? g_strdup(hi_info_row_get_name(selected)) : NULL;
    g_autofree char *key = selected ? g_strdup(hi_info_row_get_data(selected)) : NULL;
    GtkAdjustment *scroll = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(info->scroll));
    double pos = gtk_adjustment_get_value(scroll);
    gboolean table = FALSE;

    clear_details();
    info_tree_freeze();
    if (page->error) {
        set_view_type(SHELL_VIEW_DETAIL, FALSE);
        GtkWidget *status = adw_status_page_new();
        adw_status_page_set_icon_name(ADW_STATUS_PAGE(status), "dialog-warning-symbolic");
        adw_status_page_set_title(ADW_STATUS_PAGE(status), _("Information unavailable"));
        adw_status_page_set_description(ADW_STATUS_PAGE(status), page->error);
        gtk_box_append(GTK_BOX(shell->detail_view->view), status);
    } else if (!page->entry) {
        set_view_type(SHELL_VIEW_DETAIL, FALSE);
        show_overview(page);
    } else {
        gsize count;
        g_auto(GStrv) groups = g_key_file_get_groups(page->file, &count);
        for (guint i = 0; groups[i]; i++)
            if (groups[i][0] == '$')
                count--;
        set_view_type(g_key_file_get_integer(page->file, "$ShellParam$", "ViewType", NULL),
                      page->periodic);
        if (shell->view_type == SHELL_VIEW_DETAIL) {
            show_details(page->file, page->entry);
        } else {
            table = TRUE;
            module_selected_show_info_list(page->file, page->entry, groups, count, page->periodic);
            if (shell->view_type == SHELL_VIEW_PROGRESS_DUAL || shell->view_type == SHELL_VIEW_PROGRESS)
                update_progress();
        }
    }
    if (!table)
        g_list_store_remove_all(info->rows);
    info_tree_thaw();
    if (page->note && *page->note) {
        g_autofree char *note = plain_text(page->note);
        adw_banner_set_title(ADW_BANNER(shell->note), note);
        adw_banner_set_revealed(ADW_BANNER(shell->note), TRUE);
    }
    gboolean empty = !page->error && page->entry &&
        (table ? !g_list_model_get_n_items(G_LIST_MODEL(info->sort)) : !shell->detail_view->values->len);
    gtk_stack_set_visible_child_name(GTK_STACK(shell->pages), empty ? "empty" : "content");
    if (empty)
        shell_action_set_enabled(HI_ACT_SEARCH, FALSE);
    shell->loading = FALSE;
    shell_action_set_enabled(HI_ACT_COPY, !page->error && !empty);
    shell_action_set_enabled(HI_ACT_REFRESH, TRUE);
    gtk_widget_set_sensitive(shell->run, !params.skip_benchmarks && !shell->benchmark && page->entry && page->entry->store_result);
    if (table) {
        if (page->refresh && name) {
            for (guint i = 0; i < g_list_model_get_n_items(G_LIST_MODEL(info->sort)); i++) {
                g_autoptr(HiInfoRow) row = g_list_model_get_item(G_LIST_MODEL(info->sort), i);
                if (!g_strcmp0(name, hi_info_row_get_name(row)) &&
                    !g_strcmp0(key, hi_info_row_get_data(row))) {
                    gtk_single_selection_set_selected(info->selection, i);
                    break;
                }
            }
        }
        if (!gtk_single_selection_get_selected_item(info->selection) &&
            shell->view_type != SHELL_VIEW_NORMAL)
            select_marked_or_first_item(NULL);
        if (page->periodic) {
            gtk_adjustment_set_value(scroll, pos);
        } else if (!empty && !page->refresh) {
            /* The list can retain its previous anchor across a splice. */
            guint selected_index = gtk_single_selection_get_selected(info->selection);
            if (selected_index == 0 || selected_index == GTK_INVALID_LIST_POSITION)
                gtk_column_view_scroll_to(GTK_COLUMN_VIEW(info->view), 0, NULL, 0, NULL);
        }
    }
}

static void load_page(gboolean refresh, gboolean periodic)
{
    if (shell->closing)
        return;
    shell->loading = TRUE;
    g_cancellable_cancel(shell->page_cancel);
    g_clear_object(&shell->page_cancel);
    g_cancellable_cancel(shell->detail_cancel);
    clear_updates();
    shell->page_cancel = g_cancellable_new();

    if (!periodic) {
        gtk_stack_set_visible_child_name(GTK_STACK(shell->pages), "loading");
        gtk_widget_set_sensitive(shell->run, FALSE);
        shell_action_set_enabled(HI_ACT_COPY, FALSE);
        shell_action_set_enabled(HI_ACT_REFRESH, FALSE);
        shell_action_set_enabled(HI_ACT_SEARCH, FALSE);
        adw_banner_set_revealed(ADW_BANNER(shell->note), FALSE);
    }
    Page *page = g_new0(Page, 1);
    page->entry = shell->selected;
    page->refresh = refresh;
    page->periodic = periodic;
    shell_queue(shell->page_cancel, scan_page, page_ready, page, free_page);
}

void shell_do_reload(gboolean reload)
{
    load_page(reload, FALSE);
}

void shell_navigate(ShellModuleEntry *entry)
{
    shell->selected = entry;
    adw_window_title_set_title(ADW_WINDOW_TITLE(shell->title), entry ? entry->name : _("Overview"));
    gtk_widget_set_visible(shell->run, entry && (entry->flags & MODULE_FLAG_BENCHMARK));
    gtk_search_bar_set_search_mode(GTK_SEARCH_BAR(shell->search_bar), FALSE);
    gtk_editable_set_text(GTK_EDITABLE(shell->search_entry), "");
    g_clear_pointer(&current_search_text, g_free);
    gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(shell->detail_view->scroll)), 0);
    gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(shell->info_tree->scroll)), 0);
    load_page(FALSE, FALSE);
}

static void init_modules(gpointer data)
{
    GSList **out = data;
    *out = modules_load_all();
    vendor_init();
    moreinfo_init();
}

static void modules_ready(gpointer data)
{
    shell_navigation_populate(shell);
    shell_action_set_enabled(HI_ACT_REPORT, TRUE);
    shell_action_set_enabled(HI_ACT_SYNC, TRUE);
    check_for_updates();
}

static gboolean close_window(GtkWindow *window, gpointer data)
{
    shell_quit();
    return TRUE;
}

static void dismiss_note(AdwBanner *note, gpointer data)
{
    adw_banner_set_revealed(note, FALSE);
}

void shell_init(void)
{
    shell = g_new0(Shell, 1);
    params.fmt_opts = FMT_OPT_PANGO;
    update_tbl = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, destroy_update_tbl_value);
    shell->window = adw_application_window_new(hardinfo_app_get());
    gtk_window_set_title(GTK_WINDOW(shell->window), HI_APP_NAME);
    gtk_window_set_icon_name(GTK_WINDOW(shell->window), HI_APP_ID);
    gtk_window_set_default_size(GTK_WINDOW(shell->window), 1060, 740);
    gtk_widget_set_size_request(shell->window, 360, 360);
    g_signal_connect(shell->window, "close-request", G_CALLBACK(close_window), NULL);

    shell_navigation_init(shell);
    shell->toasts = adw_toast_overlay_new();
    adw_toast_overlay_set_child(ADW_TOAST_OVERLAY(shell->toasts), shell->split);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(shell->window), shell->toasts);
    AdwToolbarView *content = ADW_TOOLBAR_VIEW(adw_toolbar_view_new());
    adw_overlay_split_view_set_content(ADW_OVERLAY_SPLIT_VIEW(shell->split), GTK_WIDGET(content));
    adw_toolbar_view_add_top_bar(content, menu_init(shell));
    adw_toolbar_view_add_top_bar(content, shell->search_bar);
    shell->note = adw_banner_new("");
    adw_banner_set_button_label(ADW_BANNER(shell->note), _("Dismiss"));
    g_signal_connect(shell->note, "button-clicked", G_CALLBACK(dismiss_note), NULL);
    adw_toolbar_view_add_top_bar(content, shell->note);
    shell->run = gtk_button_new_with_label(_("Run Benchmark"));
    gtk_widget_add_css_class(shell->run, "suggested-action");
    gtk_widget_add_css_class(shell->run, "pill");
    gtk_widget_set_halign(shell->run, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(shell->run, 8);
    gtk_widget_set_margin_bottom(shell->run, 12);
    gtk_widget_set_visible(shell->run, FALSE);
    g_signal_connect(shell->run, "clicked", G_CALLBACK(shell_benchmark_run), shell);
    adw_toolbar_view_add_top_bar(content, shell->run);

    const GActionEntry copy_all = { "copy-all", copy_action };
    const GActionEntry copy_detail = { "copy-details", copy_action };
    g_action_map_add_action_entries(G_ACTION_MAP(shell->window), &copy_all, 1, NULL);
    g_action_map_add_action_entries(G_ACTION_MAP(shell->window), &copy_detail, 1, shell);
    shell_action_set_enabled(HI_ACT_SYNC, FALSE);
    shell_action_set_enabled(HI_ACT_REPORT, FALSE);
    shell_action_set_enabled(HI_ACT_COPY, FALSE);
    shell_action_set_enabled(HI_ACT_REFRESH, FALSE);
    shell_action_set_enabled(HI_ACT_SEARCH, FALSE);
    shell->pages = gtk_stack_new();
    g_signal_connect(shell->window, "realize", G_CALLBACK(watch_visibility), shell->pages);
    g_signal_connect_after(shell->pages, "map", G_CALLBACK(update_visibility), NULL);
    g_signal_connect_after(shell->pages, "unmap", G_CALLBACK(update_visibility), NULL);
    adw_toolbar_view_set_content(content, shell->pages);
    GtkWidget *spinner = adw_spinner_new();
    gtk_widget_set_halign(spinner, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(spinner, GTK_ALIGN_CENTER);
    gtk_widget_set_size_request(spinner, 32, 32);
    gtk_stack_add_named(GTK_STACK(shell->pages), spinner, "loading");
    GtkWidget *empty = adw_status_page_new();
    adw_status_page_set_icon_name(ADW_STATUS_PAGE(empty), "dialog-information-symbolic");
    adw_status_page_set_title(ADW_STATUS_PAGE(empty), _("No data available"));
    adw_status_page_set_description(ADW_STATUS_PAGE(empty),
        _("No entries were found for this section. Refresh to check again."));
    gtk_stack_add_named(GTK_STACK(shell->pages), empty, "empty");
    shell->vpaned = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
    gtk_stack_add_named(GTK_STACK(shell->pages), shell->vpaned, "content");
    shell->info_tree = info_tree_new();
    shell->detail_view = detail_view_new();
    shell->secondary = gtk_stack_new();
    gtk_stack_add_named(GTK_STACK(shell->secondary), shell->detail_view->scroll, "details");
    gtk_paned_set_start_child(GTK_PANED(shell->vpaned), shell->info_tree->scroll);
    gtk_paned_set_end_child(GTK_PANED(shell->vpaned), shell->secondary);
    gtk_window_present(GTK_WINDOW(shell->window));
    shell_queue(NULL, init_modules, modules_ready, &shell->modules, NULL);
}

GSList *shell_shutdown(void)
{
    GSList *modules = shell->modules;
    clear_updates();
    g_hash_table_unref(update_tbl);
    g_clear_object(&shell->page_cancel);
    g_clear_object(&shell->detail_cancel);
    gtk_widget_unparent(g_object_get_data(G_OBJECT(shell->detail_view->view), "context-menu"));
    gtk_widget_unparent(g_object_get_data(G_OBJECT(shell->info_tree->view), "context-menu"));
    gtk_window_destroy(GTK_WINDOW(shell->window));
    g_ptr_array_unref(shell->detail_view->values);
    g_free(shell->detail_view);
    g_free(shell->info_tree);
    g_clear_pointer(&shell, g_free);
    return modules;
}
gboolean key_is_flagged(const gchar *key) {
    return (key && *key == '$' && strchr(key+1, '$')) ? TRUE : FALSE;
}

gboolean key_is_highlighted(const gchar *key) {
    gchar *flags=NULL;
    key_get_components(key, &flags, NULL, NULL, NULL, NULL);
    if (flags && strchr(flags, '*')) {
        g_free(flags);
        return TRUE;
    }
    g_free(flags);
    return FALSE;
}

gboolean key_wants_details(const gchar *key) {
    gchar *flags=NULL;
    key_get_components(key, &flags, NULL, NULL, NULL, NULL);
    if (flags && strchr(flags, '!')) {
        g_free(flags);
        return TRUE;
    }
    g_free(flags);
    return FALSE;
}

gboolean key_value_has_vendor_string(const gchar *key) {
    gchar *flags=NULL;
    key_get_components(key, &flags, NULL, NULL, NULL, NULL);
    if (flags && strchr(flags, '^')) {
        g_free(flags);
        return TRUE;
    }
    g_free(flags);
    return FALSE;
}

gboolean key_label_is_escaped(const gchar *key) {
    gchar *flags=NULL;
    key_get_components(key, &flags, NULL, NULL, NULL, NULL);
    if (flags && strchr(flags, '@')) {
        g_free(flags);
        return TRUE;
    }
    g_free(flags);
    return FALSE;
}

gchar *key_mi_tag(const gchar *key) {
    static char flag_list[] = "*!^@";
    gchar *p = (gchar*)key, *t;
    const gchar *l;

    if (key_is_flagged(key)) {
        l = strchr(key+1, '$');
        if (*p == '$') p++; /* skip first if exists */
        while(p < l && strchr(flag_list, *p)) {
            p++;
        }
        if (strlen(p)) {
            t = g_strdup(p);
            gchar *dollar = strchr(t, '$');
            if (dollar) *dollar = 0;
            else { g_free(t); return g_strdup(""); }
            return t;
        }
    }
    return NULL;
}

const gchar *key_get_name(const gchar *key) {
    if (key_is_flagged(key))
        return strchr(key+1, '$')+1;
    return key;
}

/* key syntax:
 *  [$[<flags>][<tag>]$]<name>[#[<dis>]]
 *
 * example for key = "$*!Foo$Bar#7":
 * flags = "$*!^Foo$"  // key_is/wants_*() still works on flags
 * tag = "Foo"        // the moreinfo/icon tag
 * name = "Bar#7"     // the full unique name
 * label = "Bar"      // the label displayed
 * dis = "7"
 */
void key_get_components(const gchar *key, gchar **flags, gchar **tag, gchar **name, gchar **label, gchar **dis) {
    if (!key || !*key) return;

    const gchar *np = g_utf8_strchr(key+1, -1, '$');
    if(np) np++;

    if (*key == '$' && np) {
        /* is flagged */
        gchar *f = g_strdup(key);
        gchar *s = g_utf8_strchr(f+1, -1, '$');
	*(s+1) = 0;
	if (flags) *flags = g_strdup(f);
	if (tag) *tag = key_mi_tag(f);
	g_free(f);
    } else {
        np = key;
    }

    if (name) *name = g_strdup(np);
    if (label) {
        *label = g_strdup(np);
        gchar *lbp = g_utf8_strchr(*label, -1, '#');
        if (lbp)
            *lbp = 0;
        if (lbp && dis)
            *dis = g_strdup(lbp + 1);

        if (flags && *flags && strchr(*flags, '@')) {
            gchar *ol = *label;
            *label = g_strcompress(ol);
            g_free(ol);
        }
    }
}
