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

gboolean updating=TRUE;
gboolean closing=FALSE;

/*
 * A field that modules can update in place.  Either it lives in the
 * information list (row) or in the detail view (widget).
 */
struct UpdateTableItem {
    HiInfoRow *row;
    GtkWidget *widget;
};

/*
 * Internal Prototypes ********************************************************
 */

static void create_window(void);
static ShellTree *tree_new(void);
static ShellInfoTree *info_tree_new(void);

static void module_selected(gpointer data);
static void module_selected_show_info(ShellModuleEntry * entry,
				      gboolean reload);
static void info_selected(GObject * selection, GParamSpec * pspec, gpointer data);
static void info_selected_show_extra(const gchar *tag);
static void info_tree_set_headers_visible(gboolean visible);
static gboolean reload_section(gpointer data);
static gboolean rescan_section(gpointer data);
static gboolean update_field(gpointer data);
static gboolean is_search_supported_for_current_view(void);
void update_search_widgets_state(void);
/*
 * Globals ********************************************************************
 */

static Shell *shell = NULL;
static GHashTable *update_tbl = NULL;
static GSList *update_sfusrc = NULL;

gchar *lginterval = NULL;

/*
 * Code :) ********************************************************************
 */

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

static gboolean reset_search_background(gpointer data)
{
    GtkWidget *entry = GTK_WIDGET(data);

    gtk_widget_remove_css_class(entry, "search-miss");
    gtk_widget_remove_css_class(entry, "search-hit");

    return FALSE; /* run only once */
}

static void search_entry_flash(const gchar * css_class)
{
    gtk_widget_add_css_class(shell->search_entry, css_class);
    g_timeout_add(1000, reset_search_background, shell->search_entry);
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
	search_entry_flash("search-miss");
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

    search_entry_flash(found ? "search-hit" : "search-miss");

    gtk_editable_select_region(GTK_EDITABLE(shell->search_entry), 0, 0);
}

void update_search_widgets_state(void)
{
    gboolean supported = is_search_supported_for_current_view();

    if (!shell || !shell->search_entry)
	return;

    gtk_widget_set_sensitive(shell->search_entry, supported);
    shell_action_set_enabled(HI_ACT_SEARCH, supported);

    if (supported)
	gtk_widget_set_tooltip_text(shell->search_entry,
				    _("Enter text to search, double-click to select all"));
    else
	gtk_widget_set_tooltip_text(shell->search_entry, _("Search not available"));
}

static gboolean is_search_supported_for_current_view(void) {
    Shell *shell = shell_get_main_shell();

    if (!shell)
        return FALSE;

    return (shell->view_type == SHELL_VIEW_NORMAL
            || shell->view_type == SHELL_VIEW_DUAL
            || shell->view_type == SHELL_VIEW_PROGRESS
            || shell->view_type == SHELL_VIEW_PROGRESS_DUAL
            || shell->view_type == SHELL_VIEW_LOAD_GRAPH);
}


Shell *shell_get_main_shell(void)
{
    return shell;
}

void shell_set_update_button(GtkWidget * button)
{
    if (shell)
	shell->update_button = button;
}

void shell_clear_tree_models(Shell *shell)
{
    if(shell){
        if(shell->tree && shell->tree->items) g_list_store_remove_all(shell->tree->items);
        if(shell->info_tree && shell->info_tree->rows) g_list_store_remove_all(shell->info_tree->rows);
    }
}

void shell_clear_timeouts(Shell *shell)
{
    h_hash_table_remove_all(update_tbl);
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

gboolean shell_action_get_enabled(const gchar * action_name)
{
    GAction *action = lookup_action(action_name);

    return action ? g_action_get_enabled(action) : FALSE;
}

void shell_set_side_pane_visible(gboolean setting)
{
    if (!params.gui_running || !shell || !shell->tree)
	return;

    gtk_widget_set_visible(shell->tree->scroll, setting);
}

gboolean shell_action_get_active(const gchar * action_name)
{
    GAction *action = lookup_action(action_name);
    GVariant *state;
    gboolean value = FALSE;

    if (!action)
	return FALSE;

    state = g_action_get_state(action);
    if (state && g_variant_is_of_type(state, G_VARIANT_TYPE_BOOLEAN))
	value = g_variant_get_boolean(state);

    if (state)
	g_variant_unref(state);

    return value;
}

void shell_action_set_active(const gchar * action_name, gboolean setting)
{
    GAction *action = lookup_action(action_name);

    if (action && G_IS_SIMPLE_ACTION(action))
	g_simple_action_set_state(G_SIMPLE_ACTION(action),
				  g_variant_new_boolean(setting));
}

void shell_status_pulse(void)
{
    if (params.gui_running) {
	if(shell && shell->selected_module && strcmp(shell->selected_module->name,_("Benchmark")))
	    if(gtk_widget_get_visible(shell->progress)) gtk_progress_bar_pulse(GTK_PROGRESS_BAR(shell->progress));
	int ii=5; shell_process_events(ii);

    } else if (!params.quiet) {
	static gint counter = 0;

	fprintf(stderr, "\033[2K\033[40;37;1m %c\033[0m\r",
		"|/-\\"[counter++ % 4]);
    }
}

void shell_status_set_percentage(gint percentage)
{
    if (params.gui_running) {
	if(gtk_widget_get_visible(shell->progress)) gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(shell->progress), (float) percentage / 100.0);
    } else if (!params.quiet) {
	if (percentage < 1 || percentage >= 100) {
	    fprintf(stderr, "\033[2K");
	} else {
	    gchar pbar[] = "----------";

	    memset(pbar, '#', percentage / 10);

	    fprintf(stderr, "\r\033[40;37;1m%3d%% \033[40;34;1m"
		    "%s\033[0m\r", percentage, pbar);
	}
    }
}

void shell_view_set_enabled(gboolean setting)
{
    if (!params.gui_running)
	return;
    if (setting) {
	shell->_pulses = 0;
	widget_set_cursor(GTK_WIDGET(shell->window), "default");
    } else {
	widget_set_cursor(GTK_WIDGET(shell->window), "progress");
    }

    gtk_widget_set_sensitive(shell->hbox, setting);
    shell_action_set_enabled(HI_ACT_REFRESH, setting);
    shell_action_set_enabled(HI_ACT_COPY, setting);
    shell_action_set_enabled(HI_ACT_REPORT, setting);
    shell_action_set_enabled(HI_ACT_SYNC, setting);
    shell_action_set_enabled(HI_ACT_SIDE_PANE, setting);
    shell_action_set_enabled(HI_ACT_SEARCH, setting);
    shell_process_events(5);
    updating=!setting;
    if(!updating && closing) cb_quit();
}

void shell_status_set_enabled(gboolean setting)
{
    if (!params.gui_running)
	return;

    shell_view_set_enabled(!setting);
    if (setting)
        gtk_widget_set_visible(shell->progress, TRUE);
    else {
        gtk_widget_set_visible(shell->progress, FALSE);
	shell_status_update(_("Done."));
    }
}

void shell_do_reload(gboolean reload)
{
    if (!params.gui_running || !shell->selected)
	return;

    shell_action_set_enabled(HI_ACT_REFRESH, FALSE);
    shell_action_set_enabled(HI_ACT_COPY, FALSE);
    shell_action_set_enabled(HI_ACT_REPORT, FALSE);

    shell_status_set_enabled(TRUE);

    params.aborting_benchmarks=0;
    if(reload) module_entry_reload(shell->selected);
    if(!params.aborting_benchmarks) {
        module_selected(NULL);
    } else {
        shell_status_set_enabled(FALSE);
    }

    params.aborting_benchmarks=0;

    shell_action_set_enabled(HI_ACT_REFRESH, TRUE);
    shell_action_set_enabled(HI_ACT_COPY, TRUE);
    shell_action_set_enabled(HI_ACT_REPORT, TRUE);
}

void shell_status_update(const gchar * message)
{
    if (params.gui_running) {
        if(gtk_widget_get_visible(shell->status)) gtk_label_set_markup(GTK_LABEL(shell->status), message);
    } else if (!params.quiet) {
	fprintf(stderr, "\033[2K\033[40;37;1m %s\033[0m\r", message);
    }
}

/*
 * "close-request" replaces the GTK3 "delete-event" signal.  While an update is
 * running the window is not destroyed; shell_view_set_enabled() finishes the
 * job when the update ends.
 */
static gboolean close_request_event(GtkWindow *window, gpointer user_data)
{
    (void)window; (void)user_data;

    if (!updating)
        return FALSE;

    closing = TRUE;

    return TRUE;
}

static void destroy_widget_cb(GtkWidget *widget, gpointer user_data)
{
    (void)widget; (void)user_data;

    cb_quit();
}

/*
 * Color scheme tracking.
 *
 * GTK4 publishes the effective color scheme through GtkSettings, which
 * replaces the GTK3 heuristics that sniffed org.gnome.desktop.interface
 * GSettings and the theme_text_color luminance.  The
 * gtk-interface-color-scheme property is Since: 4.20, so it is read as a
 * plain integer to keep the 4.10 floor working; the values match
 * GtkInterfaceColorScheme.
 */
#define HI_COLOR_SCHEME_UNSUPPORTED 0
#define HI_COLOR_SCHEME_DEFAULT     1
#define HI_COLOR_SCHEME_DARK        2
#define HI_COLOR_SCHEME_LIGHT       3

static gboolean color_scheme_is_dark(void)
{
    gint scheme = HI_COLOR_SCHEME_DEFAULT;
    gboolean prefer_dark = FALSE;

    g_object_get(gtk_settings_get_default(),
                 "gtk-interface-color-scheme", &scheme,
                 "gtk-application-prefer-dark-theme", &prefer_dark,
                 NULL);

    if (scheme == HI_COLOR_SCHEME_DARK)
        return TRUE;
    if (scheme == HI_COLOR_SCHEME_LIGHT)
        return FALSE;

    return prefer_dark;
}

static void color_scheme_apply(void)
{
    params.darkmode = color_scheme_is_dark() ? 1 : 0;

    if (shell && shell->loadgraph)
        live_graph_set_theme(LIVE_GRAPH(shell->loadgraph),
                             params.darkmode ? LIVE_GRAPH_THEME_DARK
                                             : LIVE_GRAPH_THEME_LIGHT);
}

static void color_scheme_changed(GObject *object, GParamSpec *pspec, gpointer data)
{
    (void)object; (void)pspec; (void)data;

    if (color_scheme_is_dark() == (params.darkmode != 0))
        return;

    color_scheme_apply();

    /* Redraw the parts of the UI that picked colors from the old scheme. */
    if (params.gui_running && shell && shell->selected)
        shell_do_reload(FALSE);
}

static void close_note(GtkWidget * widget, gpointer user_data)
{
    (void)widget; (void)user_data;

    gtk_widget_set_visible(shell->note->box, FALSE);
}

/*
 * The "note" strip shown above the information list.  GTK3 drew it with
 * gtk_widget_override_color()/gtk_widget_modify_bg(); GTK4 does the same with a
 * CSS class, so the strip follows the system theme.  See app_css below.
 */
static ShellNote *note_new(void)
{
    ShellNote *note;
    GtkWidget *hbox, *icon, *button;

    note = g_new0(ShellNote, 1);
    note->label = gtk_label_new("");
    note->box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);

    gtk_widget_add_css_class(note->box, "hardinfo-note");

    button = gtk_button_new();
    gtk_widget_add_css_class(button, "flat");
    icon = icon_cache_get_image_at_size("close.svg", 16, 16);
    gtk_button_set_child(GTK_BUTTON(button), icon);
    gtk_widget_set_valign(button, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(button, _("Dismiss"));
    g_signal_connect(button, "clicked", G_CALLBACK(close_note), NULL);

    hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start(hbox, 6);
    gtk_widget_set_margin_end(hbox, 2);
    gtk_widget_set_margin_top(hbox, 2);
    gtk_widget_set_margin_bottom(hbox, 2);

    icon = icon_cache_get_image("dialog-information.svg");
    gtk_widget_set_valign(icon, GTK_ALIGN_CENTER);

    gtk_box_append(GTK_BOX(hbox), icon);
    gtk_label_set_wrap(GTK_LABEL(note->label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(note->label), 0.0f);
    gtk_widget_set_hexpand(note->label, TRUE);
    gtk_box_append(GTK_BOX(hbox), note->label);
    gtk_box_append(GTK_BOX(hbox), button);

    gtk_box_append(GTK_BOX(note->box), hbox);

    return note;
}

void shell_set_title(Shell *shell, gchar *subtitle)
{
    if (subtitle) {
        gchar *tmp;

        tmp = g_strdup_printf(_("%s - System Information and Benchmark"), subtitle);
        gtk_window_set_title(GTK_WINDOW(shell->window), tmp);

        g_free(tmp);
    } else {
        gtk_window_set_title(GTK_WINDOW(shell->window), _("System Information and Benchmark"));
    }
}

/*
 * The application stylesheet.  Kept deliberately tiny: everything else comes
 * from the system theme.  APP priority means the user's own ~/.config/gtk-4.0
 * still wins over us.
 */
static const char app_css[] =
    /* The note strip used to be painted with gtk_widget_modify_bg(). */
    ".hardinfo-note {"
    "  background-color: alpha(@accent_bg_color, 0.18);"
    "  border-top: 1px solid alpha(currentColor, 0.12);"
    "}"
    /* Group headings in the info list (ordinary rows, see HiInfoRow). */
    ".hardinfo-group-header {"
    "  font-weight: bold;"
    "  padding: 2px 6px;"
    "}";

static void load_app_css(void)
{
    GtkCssProvider *provider = gtk_css_provider_new();

    gtk_css_provider_load_from_string(provider, app_css);

    gtk_style_context_add_provider_for_display(gdk_display_get_default(),
                                               GTK_STYLE_PROVIDER(provider),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

static void create_window(void)
{
    GtkWidget *status_box;

    shell = g_new0(Shell, 1);

    shell->window = gtk_application_window_new(hardinfo_app_get());
    gtk_window_set_icon_name(GTK_WINDOW(shell->window), "hardinfo2");
    shell_set_title(shell, NULL);
    gtk_window_set_default_size(GTK_WINDOW(shell->window), 1280, 800);

    g_signal_connect(shell->window, "close-request",
                     G_CALLBACK(close_request_event), NULL);
    g_signal_connect(shell->window, "destroy",
                     G_CALLBACK(destroy_widget_cb), NULL);

    load_app_css();

    /* Dark mode comes from GtkSettings; UFLinux sets color-scheme=prefer-dark. */
    color_scheme_apply();
    g_signal_connect(gtk_settings_get_default(),
                     "notify::gtk-interface-color-scheme",
                     G_CALLBACK(color_scheme_changed), NULL);
    g_signal_connect(gtk_settings_get_default(),
                     "notify::gtk-application-prefer-dark-theme",
                     G_CALLBACK(color_scheme_changed), NULL);

    shell->content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_window_set_child(GTK_WINDOW(shell->window), shell->content);

    /* Header bar with the actions, plus the menu/search actions. */
    shell->header_bar = menu_init(shell);
    gtk_window_set_titlebar(GTK_WINDOW(shell->window), shell->header_bar);

    gtk_box_append(GTK_BOX(shell->content), shell->search_bar);

    update_search_widgets_state();

    /* Bottom status row: message on the left, progress bar on the right. */
    status_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(status_box, "caption");
    gtk_widget_set_margin_start(status_box, 6);
    gtk_widget_set_margin_end(status_box, 6);
    gtk_widget_set_margin_top(status_box, 2);
    gtk_widget_set_margin_bottom(status_box, 2);

    shell->status = gtk_label_new(_("Starting..."));
    gtk_label_set_xalign(GTK_LABEL(shell->status), 0.0f);
    gtk_widget_set_valign(shell->status, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(status_box), shell->status);

    shell->progress = gtk_progress_bar_new();
    gtk_progress_bar_set_pulse_step(GTK_PROGRESS_BAR(shell->progress), 0.10);
    gtk_widget_set_valign(shell->progress, GTK_ALIGN_CENTER);
    gtk_widget_set_size_request(shell->progress, 180, -1);
    gtk_widget_set_visible(shell->progress, FALSE);
    gtk_box_append(GTK_BOX(status_box), shell->progress);

    /* Main row: sidebar on the left, list + notebook + note on the right. */
    shell->hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_vexpand(shell->hbox, TRUE);
    gtk_box_append(GTK_BOX(shell->content), shell->hbox);

    shell->right_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(shell->right_vbox, TRUE);
    gtk_widget_set_vexpand(shell->right_vbox, TRUE);
    gtk_box_append(GTK_BOX(shell->hbox), shell->right_vbox);

    /* The paned holds the information list and the detail/graph notebook, i.e.
     * everything that should soak up the spare height.  GtkBoxLayout only hands
     * surplus space to children whose compute_expand() is set, and GtkListView /
     * GtkColumnView implement none of their own, so the flag has to be explicit -
     * without it the paned collapses to its minimum height on views that hide the
     * list (SHELL_VIEW_DETAIL) and the bottom of the window stays empty. */
    shell->vpaned = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
    gtk_widget_set_vexpand(shell->vpaned, TRUE);
    gtk_box_append(GTK_BOX(shell->right_vbox), shell->vpaned);

    shell->note = note_new();
    gtk_box_append(GTK_BOX(shell->right_vbox), shell->note->box);

    shell->notebook = gtk_notebook_new();
    gtk_notebook_set_show_tabs(GTK_NOTEBOOK(shell->notebook), FALSE);
    gtk_notebook_set_show_border(GTK_NOTEBOOK(shell->notebook), FALSE);
    gtk_paned_set_end_child(GTK_PANED(shell->vpaned), shell->notebook);

    gtk_box_append(GTK_BOX(shell->content), status_box);

    //Check packaging
    gchar *pkgok=NULL,*p;
    //minimum of packages installed by hardinfo2 package - as specified on README.md
    if(!check_program("awk"))                                     {p=pkgok;pkgok=g_strconcat("gawk\n", pkgok, NULL);g_free(p);}
    if(!check_program("dmidecode"))                               {p=pkgok;pkgok=g_strconcat("dmidecode\n", pkgok, NULL);g_free(p);}
    if(!check_program("xdg-open"))                                {p=pkgok;pkgok=g_strconcat("xdg-open / xdg-utils\n", pkgok, NULL);g_free(p);}
    if(strstr(PACK_REQ,"udisk") && !check_program("udisksctl"))   {p=pkgok;pkgok=g_strconcat("udisk2\n", pkgok, NULL);g_free(p);}
    if(strstr(PACK_REQ,"vulkan") && !check_program("vulkaninfo")) {p=pkgok;pkgok=g_strconcat("vulkaninfo / vulkan-tools\n", pkgok, NULL);g_free(p);}
    if(!check_program("glxinfo"))                                 {p=pkgok;pkgok=g_strconcat("glxinfo / mesa-utils\n", pkgok, NULL);g_free(p);}
    if(strstr(PACK_REQ,"iperf") && !check_program("iperf3"))      {p=pkgok;pkgok=g_strconcat("iperf3\n", pkgok, NULL);g_free(p);}
    if(strstr(PACK_REQ,"sysbench") && !check_program("sysbench")) {p=pkgok;pkgok=g_strconcat("sysbench\n", pkgok, NULL);g_free(p);}
    //no binary in qt5/6-base package
    //randr optional
    //if(strstr(PACK_REQ,"randr") && !check_program("xrandr"))      {p=pkgok;pkgok=g_strconcat("xrandr\n", pkgok, NULL);g_free(p);}
    //fwupd optional
    //if(strstr(PACK_REQ,"fwupd") && !check_program("fwupdtool") && !check_program("fwupdmgr") ) {p=pkgok;pkgok=g_strconcat("fwupd\n", pkgok, NULL);g_free(p);}
    if(pkgok){
	shell_message_dialog(GTK_WINDOW(shell->window), GTK_MESSAGE_ERROR,
			     _("<b>Hardinfo2 not packaged correctly</b>\n\nMissing packages:\n\n%s\n\nPlease fix by installing manually"),
			     pkgok);
	g_free(pkgok);
    }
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
    GtkColumnViewColumn *column;
    gchar *progress_text;
    struct {
        const gchar *text;
        gboolean visible;
        int column_id;
    } columns[5];
    int column_count = 0;

    if (value && *value) {
        progress_text = g_strdup(value);
    } else {
        /* fallback: format value of progress */
        progress_text = g_strdup_printf("%.1f%%", progress);
    }

    if (shell && shell->info_tree && view) {
        GListModel *columns_model = gtk_column_view_get_columns(view);
        guint c;

        for (c = 0; c < g_list_model_get_n_items(columns_model); c++) {
            column = GTK_COLUMN_VIEW_COLUMN(g_list_model_get_item(columns_model, c));

            if (column && gtk_column_view_column_get_visible(column)) {
                if (column == shell->info_tree->col_progress) {
                    columns[column_count].text = progress_text;
                    columns[column_count].visible = TRUE;
                    columns[column_count].column_id = INFO_COL_PROGRESS;
                    column_count++;
                } else if (column == shell->info_tree->col_textvalue) {
                    columns[column_count].text = name;
                    columns[column_count].visible = TRUE;
                    columns[column_count].column_id = INFO_COL_NAME;
                    column_count++;
                } else if (column == shell->info_tree->col_value) {
                    columns[column_count].text = value;
                    columns[column_count].visible = TRUE;
                    columns[column_count].column_id = INFO_COL_VALUE;
                    column_count++;
                } else if (column == shell->info_tree->col_extra1) {
                    columns[column_count].text = extra1;
                    columns[column_count].visible = TRUE;
                    columns[column_count].column_id = INFO_COL_EXTRA1;
                    column_count++;
                } else if (column == shell->info_tree->col_extra2) {
                    columns[column_count].text = extra2;
                    columns[column_count].visible = TRUE;
                    columns[column_count].column_id = INFO_COL_EXTRA2;
                    column_count++;
                }
            }

            g_object_unref(column);
        }
    } else {
        columns[0].text = progress_text;
        columns[0].visible = !!progress_text;
        columns[0].column_id = INFO_COL_PROGRESS;

        columns[1].text = name;
        columns[1].visible = !!name;
        columns[1].column_id = INFO_COL_NAME;

        columns[2].text = value;
        columns[2].visible = !!value;
        columns[2].column_id = INFO_COL_VALUE;

        columns[3].text = extra1;
        columns[3].visible = !!extra1;
        columns[3].column_id = INFO_COL_EXTRA1;

        columns[4].text = extra2;
        columns[4].visible = !!extra2;
        columns[4].column_id = INFO_COL_EXTRA2;

        column_count = 5;
    }

    gboolean first = TRUE;
    gint i;

    /* append text with display order */
    for (i = 0; i < column_count; i++) {
        if (columns[i].visible && columns[i].text) {
            if (!first)
                g_string_append(clipboard_text, "\t");

            g_string_append(clipboard_text, columns[i].text);
            first = FALSE;
        }

        if (columns[i].column_id == INFO_COL_PROGRESS && columns[i].text) {
            g_free((gchar*)columns[i].text);
        }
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

        if (pos == GTK_INVALID_LIST_POSITION)
            return;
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

    if (first)
        return;

    gdk_clipboard_set_text(gdk_display_get_clipboard(gdk_display_get_default()),
                           clipboard_text->str);

    g_string_free(clipboard_text, TRUE);
}

static gchar* remove_html_tags(const gchar *text) {
    if (!text)
        return NULL;

    GString *result = g_string_new("");
    gboolean in_tag = FALSE;

    gint i = 0;
    while (text[i]) {
        if (text[i] == '<') {
            in_tag = TRUE;
        } else if (text[i] == '>') {
            in_tag = FALSE;
        } else if (!in_tag) {
            g_string_append_c(result, text[i]);
        }
	i++;
    }

    return g_string_free(result, FALSE);
}

/* sort by position */
static gint compare_widget_positions(gconstpointer a, gconstpointer b) {
    const PositionedWidget *pa = (const PositionedWidget *)a;
    const PositionedWidget *pb = (const PositionedWidget *)b;

    /* sort from top to bottom */
    if (pa->y != pb->y)
        return pa->y - pb->y;

    /* sort from left to right */
    return pa->x - pb->x;
}

static void collect_labels_with_positions(GtkWidget *widget, GList **labels, GtkWidget *toplevel) {
    if (GTK_IS_LABEL(widget)) {
        /* get position relative to the detail view container */
        graphene_point_t origin = { 0, 0 };
        graphene_point_t point;

        if (gtk_widget_compute_point(widget, toplevel, &origin, &point)) {
            PositionedWidget *pw = g_new0(PositionedWidget, 1);
            pw->widget = widget;
            pw->x = (gint)point.x;
            pw->y = (gint)point.y;
            *labels = g_list_prepend(*labels, pw);
        }
    }

    /* In GTK4 any widget may have children, so recurse unconditionally. */
    for (GtkWidget *child = gtk_widget_get_first_child(widget); child;
         child = gtk_widget_get_next_sibling(child)) {
        collect_labels_with_positions(child, labels, toplevel);
    }
}

static void copy_detail_view_to_clipboard(GtkWidget *menu_item, gpointer user_data) {
    DetailView *detail_view = (DetailView *)user_data;
    GString *clipboard_text = g_string_new("");
    gboolean first = TRUE;
    /* collect_labels_with_positions may not change this, so it should be NULL */
    GList *positioned_labels = NULL;
    GList *iter;

    collect_labels_with_positions(detail_view->view, &positioned_labels, detail_view->view);
    /* sort by position (top to bottom, left to right) */
    positioned_labels = g_list_sort(positioned_labels, compare_widget_positions);

    /* get text by position in order */
    for (iter = positioned_labels; iter; iter = iter->next) {
        PositionedWidget *pw = (PositionedWidget *)iter->data;

        if (GTK_IS_LABEL(pw->widget)) {
            gchar *text = NULL;
            g_object_get(pw->widget, "label", &text, NULL);

            if (text && *text) {
                /* remove HTML <> */
                gchar *clean_text = remove_html_tags(text);

                if (clean_text && *clean_text) {
                    if (!first)
                        g_string_append(clipboard_text, "\n");

                    g_string_append(clipboard_text, clean_text);
                    first = FALSE;
                }

                g_free(clean_text);
            }

            g_free(text);
        }

        g_free(pw);
    }

    g_list_free(positioned_labels);

    gdk_clipboard_set_text(gdk_display_get_clipboard(gdk_display_get_default()),
                           clipboard_text->str);
    g_string_free(clipboard_text, TRUE);
}

static void copy_selected_row_to_clipboard(GtkWidget *menu_item, gpointer user_data) {
    (void)menu_item;
    copy_rows_to_clipboard(GTK_WIDGET(user_data), FALSE);
}

static void copy_all_rows_to_clipboard(GtkWidget *menu_item, gpointer user_data) {
    (void)menu_item;
    copy_rows_to_clipboard(GTK_WIDGET(user_data), TRUE);
}



void shell_copy_selection_to_clipboard(void)
{
    if (!params.gui_running || !shell)
	return;

    if (shell->view_type == SHELL_VIEW_DETAIL && shell->detail_view) {
	copy_detail_view_to_clipboard(NULL, shell->detail_view);
	return;
    }

    if (shell->info_tree && shell->info_tree->view)
	copy_rows_to_clipboard(shell->info_tree->view, FALSE);
}

/*
 * GTK4 removed GtkMenu.  Context menus are GtkPopovers holding flat buttons,
 * built once and popped up where the right-click happened.
 */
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

static GtkWidget *context_menu_row_new(const char *label, GCallback callback,
                                       gpointer user_data)
{
    GtkWidget *button = gtk_button_new_with_label(label);

    gtk_widget_add_css_class(button, "flat");
    g_signal_connect(button, "clicked", callback, user_data);

    return button;
}

typedef struct {
    GtkWidget *copy_row_button;
    GtkWidget *view;
} InfoTreeContextMenu;

static void info_tree_context_menu_refresh(GObject *object, GParamSpec *pspec,
                                           InfoTreeContextMenu *menu)
{
    (void)object;
    (void)pspec;

    gtk_widget_set_sensitive(menu->copy_row_button,
                             gtk_single_selection_get_selected(shell->info_tree->selection)
                             != GTK_INVALID_LIST_POSITION);
}

static void info_tree_context_menu_new(GtkWidget *parent, GtkWidget *view)
{
    InfoTreeContextMenu *menu = g_new0(InfoTreeContextMenu, 1);
    GtkWidget *popover = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    menu->view = view;
    menu->copy_row_button = context_menu_row_new(_("Copy selected row"),
                                                 G_CALLBACK(copy_selected_row_to_clipboard),
                                                 view);
    gtk_widget_set_sensitive(menu->copy_row_button, FALSE);

    gtk_box_append(GTK_BOX(box), menu->copy_row_button);
    gtk_box_append(GTK_BOX(box), context_menu_row_new(_("Copy all rows"),
                                                      G_CALLBACK(copy_all_rows_to_clipboard),
                                                      view));
    gtk_widget_set_size_request(box, 220, -1);

    gtk_popover_set_child(GTK_POPOVER(popover), box);
    gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
    gtk_popover_set_autohide(GTK_POPOVER(popover), TRUE);
    g_signal_connect(popover, "notify::visible",
                     G_CALLBACK(info_tree_context_menu_refresh), menu);
    g_object_set_data_full(G_OBJECT(popover), "hi-menu", menu, g_free);

    gtk_widget_set_parent(popover, parent);
    context_menu_attach(parent, popover);
}

static void detail_view_context_menu_new(GtkWidget *parent, DetailView *detail_view)
{
    GtkWidget *popover = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    gtk_box_append(GTK_BOX(box), context_menu_row_new(_("Copy all text"),
                                                      G_CALLBACK(copy_detail_view_to_clipboard),
                                                      detail_view));
    gtk_widget_set_size_request(box, 180, -1);

    gtk_popover_set_child(GTK_POPOVER(popover), box);
    gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
    gtk_popover_set_autohide(GTK_POPOVER(popover), TRUE);

    gtk_widget_set_parent(popover, parent);
    context_menu_attach(parent, popover);
}

/* disable context menus recursively */
static void disable_context_menus(GtkWidget *widget) {
    if (GTK_IS_LABEL(widget)) {
        gtk_label_set_selectable(GTK_LABEL(widget), FALSE);
    }

    /* Any widget may have children in GTK4, so recurse unconditionally. */
    for (GtkWidget *child = gtk_widget_get_first_child(widget); child;
         child = gtk_widget_get_next_sibling(child)) {
        disable_context_menus(child);
    }
}

DetailView *detail_view_new(void)
{
    DetailView *detail_view;

    detail_view = g_new0(DetailView, 1);
    detail_view->scroll = gtk_scrolled_window_new();
    detail_view->view = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(detail_view->scroll),
                                  detail_view->view);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(detail_view->scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);

    /* enable right-click context menu for detail view */
    detail_view_context_menu_new(detail_view->scroll, detail_view);

    return detail_view;
}

static gboolean select_first_tree_item(gpointer data)
{
    if (g_list_model_get_n_items(G_LIST_MODEL(shell->tree->items)) > 0)
        gtk_single_selection_set_selected(shell->tree->selection, 0);

    /* Start with the keyboard inside the sidebar: without this the first Tab
     * lands on a header bar button and the arrows do nothing at all. */
    if (shell->tree->view)
        gtk_widget_grab_focus(shell->tree->view);

    return FALSE;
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

    //fetching data -u is used
    if (setting || params.bench_user_note) {
        sync_manager_update_on_startup(0);
    }
}

gboolean hardinfo_link(const gchar *uri) {
    /* Clicked link events pass through here on their
     * way to the default handler (xdg-open).
     *
     * TODO: In the future, links could be used to
     * jump to different pages in hardinfo.
     *
     * if (g_str_has_prefix(uri, "hardinfo2:")) {
     *       hardinfo_navigate(g_utf8_strchr(uri, strlen("hardinfo2"), ':') + 1);
     *       return TRUE;
     * }
     */

    return FALSE; /* didn't handle it */
}

void shell_set_transient_dialog(GtkWindow *dialog)
{
    //DEBUG("TRANSIENT_DIALOG CHANGED!!!!!");
    shell->transient_dialog = dialog ? dialog : GTK_WINDOW(shell->window);
}

void shell_init(GSList * modules)
{
    gchar *path;
    unsigned int latest_ver=0,u1=0,u2=0,u3=0,a1=0,a2=0,a3=0,app_ver=0;
    int fd=-1;

    if (shell) {
	g_error("Shell already created");
	return;
    }

    DEBUG("initializing shell");

    uri_set_function(hardinfo_link);
    params.fmt_opts = FMT_OPT_PANGO;

    create_window();

    path = g_build_filename(g_get_user_config_dir(), "hardinfo2","blobs-update-version.json", NULL);
    fd = open(path,O_RDONLY);
    if(fd>=0){
        char *buf=NULL;
	struct stat st;
	stat(path,&st);
	if(st.st_size>0){
	    buf=g_malloc(st.st_size+1);
	    if(buf){
	        int i=read(fd, buf, st.st_size);
	        if(i>0){
		    buf[i]=0;
		    char *s=strstr(buf,"\"latest-program-version\"");
	            if(s && sscanf(s,"\"latest-program-version\":\"%u.%u.%u\"",&u1,&u2,&u3)==3) latest_ver=u1*10000+u2*100+u3;
	        }
	    }
        }
        close(fd);
	g_free(buf);
    }
    g_free(path);
    if(sscanf(VERSION,"%u.%u.%u",&a1,&a2,&a3)==3) app_ver=a1*10000+a2*100+a3;
    /* Show update button if newer version is available */
    if (shell->update_button)
	gtk_widget_set_visible(shell->update_button, latest_ver > app_ver);

    shell->tree = tree_new();
    shell->info_tree = info_tree_new();
    /* 1800 samples at ~1/s gives ~30 minutes of history. */
    shell->loadgraph = live_graph_new(1800, 10);//max 10 graphs
    live_graph_set_theme(LIVE_GRAPH(shell->loadgraph),
                         params.darkmode ? LIVE_GRAPH_THEME_DARK
                                         : LIVE_GRAPH_THEME_LIGHT);
    shell->detail_view = detail_view_new();
    shell_set_transient_dialog(NULL);

    update_tbl = g_hash_table_new_full(g_str_hash, g_str_equal,
                                       g_free, destroy_update_tbl_value);

    gtk_box_prepend(GTK_BOX(shell->hbox), shell->tree->scroll);
    gtk_paned_set_start_child(GTK_PANED(shell->vpaned), shell->info_tree->scroll);
    gtk_paned_set_resize_start_child(GTK_PANED(shell->vpaned), TRUE);
    gtk_paned_set_shrink_start_child(GTK_PANED(shell->vpaned), FALSE);

    gtk_notebook_append_page(GTK_NOTEBOOK(shell->notebook),
			     shell->loadgraph,
			     NULL);
    gtk_notebook_append_page(GTK_NOTEBOOK(shell->notebook),
                             shell->detail_view->scroll, NULL);

    gtk_notebook_set_show_tabs(GTK_NOTEBOOK(shell->notebook), FALSE);
    gtk_notebook_set_show_border(GTK_NOTEBOOK(shell->notebook), FALSE);

    shell->tree->modules = modules;

    check_for_updates();

    hi_tree_items_populate(shell->tree->items, shell->tree->modules);

    gtk_widget_set_visible(shell->notebook, FALSE);
    gtk_widget_set_visible(shell->note->box, FALSE);

    /* GTK4 has no gtk_widget_show() for windows; presenting maps the window
     * and gives it its default size. */
    gtk_window_present(GTK_WINDOW(shell->window));

    g_idle_add(select_first_tree_item, NULL);
}

static gboolean update_field(gpointer data)
{
    ShellFieldUpdate *fu;
    struct UpdateTableItem *item;

    fu = (ShellFieldUpdate *)data;
    g_return_val_if_fail(fu != NULL, FALSE);

    item = g_hash_table_lookup(update_tbl, fu->field_name);
    if (!item) {
        return FALSE;
    }

    /* if the entry is still selected, update it */
    if (fu->entry->selected && fu->entry->fieldfunc) {
        gchar *value = fu->entry->fieldfunc(fu->field_name);
        gdouble v;

        if (item->row) {
            /*
             * this function is also used to feed the load graph when ViewType
             * is SHELL_VIEW_LOAD_GRAPH
             */
            if (shell->view_type == SHELL_VIEW_LOAD_GRAPH &&
                item->row == gtk_single_selection_get_selected_item(
                                 GTK_SINGLE_SELECTION(shell->info_tree->selection))) {
                v = atof(value);
                if (strstr(value, "KiB")) v *= 1024;
                if (strstr(value, "MHz")) v *= 1000000;
                /* push the value on the first signal and leave the
                 * remaining signals blank for this sample */
                live_graph_push(LIVE_GRAPH(shell->loadgraph), 0, v);
                gint s = 1;
                while (s < live_graph_n_signals(LIVE_GRAPH(shell->loadgraph))) {
                    live_graph_push(LIVE_GRAPH(shell->loadgraph), s, LG_NO_VALUE);
                    s++;
                }
            }

            hi_info_row_set_value(item->row, value);
        } else {
            GtkWidget *value_icon = gtk_widget_get_first_child(item->widget);
            GtkWidget *value_label = value_icon ?
                gtk_widget_get_next_sibling(value_icon) : NULL;
            if (value_label && GTK_IS_LABEL(value_label) && value)
                gtk_label_set_markup(GTK_LABEL(value_label), value);
        }

        g_free(value);
        return TRUE;
    }

    if (update_sfusrc) {
        GSList *sfu;

        for (sfu = update_sfusrc; sfu; sfu = sfu->next) {
            g_free(sfu->data);
        }

        g_slist_free(update_sfusrc);
        update_sfusrc = NULL;
    }

    /* otherwise, cleanup and destroy the timeout */
    g_free(fu->field_name);
    g_free(fu);

    return FALSE;
}

/* The first argument names the Shell member holding the scrolled window.
 * GTK4's GtkScrollbar is not a GtkRange, so the scroll adjustments carry the
 * position instead. */
#define SCROLL_SET_VALUE(which, adjustment, value)			       \
    gtk_adjustment_set_value(						       \
        gtk_scrolled_window_get_##adjustment(				       \
            GTK_SCROLLED_WINDOW(shell->which->scroll)), value)
#define SCROLL_GET_VALUE(which, adjustment)				       \
    gtk_adjustment_get_value(						       \
        gtk_scrolled_window_get_##adjustment(				       \
            GTK_SCROLLED_WINDOW(shell->which->scroll)))

static void detail_view_clear(DetailView *detail_view)
{
    GtkWidget *view = shell->detail_view->view;
    GtkWidget *child;

    (void)detail_view;
    while ((child = gtk_widget_get_first_child(view)) != NULL)
        gtk_box_remove(GTK_BOX(view), child);
}

static gboolean reload_section(gpointer data)
{
    ShellModuleEntry *entry = (ShellModuleEntry *)data;

    if (entry->selected) {
        guint selected;
        double pos_info_scroll;
        double pos_detail_scroll;

        /* GTK4 has no window update freezing; the event pump below keeps the
         * UI responsive while the section is rebuilt. */

        /* save current position */
        pos_info_scroll = SCROLL_GET_VALUE(info_tree, vadjustment);
        pos_detail_scroll = SCROLL_GET_VALUE(detail_view, vadjustment);

        /* gets the current selected row from the sort model */
        selected = gtk_single_selection_get_selected(shell->info_tree->selection);

        /* update the information, clear the list and populate it again */
        module_entry_reload(entry);
        module_selected_show_info(entry, TRUE);

        /* if there was a selection, reselect it */
        if (selected != GTK_INVALID_LIST_POSITION)
            select_and_scroll_to_found_item(selected);

        /* restore position */
        if (pos_info_scroll) {
            if (strcmp(shell->selected_module->name, _("Network")) == 0) {
                shell_process_events(5);
            }
            SCROLL_SET_VALUE(info_tree, vadjustment, pos_info_scroll);
        }
        if (pos_detail_scroll)
            SCROLL_SET_VALUE(detail_view, vadjustment, pos_detail_scroll);
    }

    return FALSE;
}

static gboolean rescan_section(gpointer data)
{
    ShellModuleEntry *entry = (ShellModuleEntry *) data;

    module_entry_reload(entry);

    return entry->selected;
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
        gtk_widget_add_css_class(label, "hardinfo-group-header");
        gtk_label_set_text(GTK_LABEL(label), hi_info_row_get_name(HI_INFO_ROW(item)));
        return;
    }

    gtk_widget_remove_css_class(label, "hardinfo-group-header");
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

/* The progress cell shows a bar with the row's text overlaid on top of it.
 * GtkProgressBar only prints plain text, and the overlay would swallow the
 * cell's input, so both are driven by hand. */
typedef struct {
    GtkWidget *bar;
    GtkWidget *label;
} InfoProgressCell;

static void info_progress_cell_refresh(InfoProgressCell *cell, HiInfoRow *row)
{
    const double fraction = hi_info_row_get_progress(row);
    const char *text = hi_info_row_get_value(row);

    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(cell->bar),
                                  fraction < 0 ? 0.0 : fraction);
    gtk_label_set_text(GTK_LABEL(cell->label), "");
    gtk_label_set_markup(GTK_LABEL(cell->label), text ? text : "");
}

static void info_row_setup_progress(GtkSignalListItemFactory *factory,
                                    GtkListItem *list_item,
                                    gpointer user_data)
{
    GtkWidget *overlay = gtk_overlay_new();
    GtkWidget *bar = gtk_progress_bar_new();
    GtkWidget *label = gtk_label_new(NULL);
    InfoProgressCell *cell;

    (void)factory;
    (void)user_data;

    gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(bar), FALSE);
    gtk_widget_set_hexpand(bar, TRUE);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), bar);

    gtk_label_set_xalign(GTK_LABEL(label), 0.5);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_label_set_use_markup(GTK_LABEL(label), TRUE);
    gtk_widget_set_can_target(label, FALSE);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), label);

    gtk_list_item_set_child(list_item, overlay);
    cell = g_new(InfoProgressCell, 1);
    cell->bar = bar;
    cell->label = label;
    g_object_set_data_full(G_OBJECT(overlay), "hardinfo-progress", cell, g_free);
}

static void info_row_bind_progress(GtkSignalListItemFactory *factory,
                                   GtkListItem *list_item,
                                   gpointer user_data)
{
    GObject *item = gtk_list_item_get_item(list_item);
    GtkWidget *overlay = gtk_list_item_get_child(list_item);
    InfoProgressCell *cell = g_object_get_data(G_OBJECT(overlay), "hardinfo-progress");

    (void)factory;
    (void)user_data;

    if (!HI_IS_INFO_ROW(item) || hi_info_row_is_group(HI_INFO_ROW(item))) {
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(cell->bar), 0.0);
        gtk_label_set_text(GTK_LABEL(cell->label), "");
        return;
    }

    info_progress_cell_refresh(cell, HI_INFO_ROW(item));
    g_signal_connect_swapped(item, "notify::value", G_CALLBACK(info_progress_cell_refresh), cell);
    g_signal_connect_swapped(item, "notify::progress", G_CALLBACK(info_progress_cell_refresh), cell);
    g_object_set_data(G_OBJECT(overlay), "hardinfo-progress-row", item);
}

static void info_row_unbind_progress(GtkSignalListItemFactory *factory,
                                     GtkListItem *list_item,
                                     gpointer user_data)
{
    GtkWidget *overlay = gtk_list_item_get_child(list_item);
    GObject *row = g_object_get_data(G_OBJECT(overlay), "hardinfo-progress-row");
    InfoProgressCell *cell = g_object_get_data(G_OBJECT(overlay), "hardinfo-progress");

    (void)factory;
    (void)list_item;
    (void)user_data;

    if (row == NULL)
        return;

    g_signal_handlers_disconnect_matched(row, G_SIGNAL_MATCH_FUNC | G_SIGNAL_MATCH_DATA,
                                         0, 0, NULL,
                                         (GCallback)info_progress_cell_refresh, cell);
    g_object_set_data(G_OBJECT(overlay), "hardinfo-progress-row", NULL);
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
        return G_SOURCE_CONTINUE;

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

    gtk_widget_add_tick_callback(shell->window, vpaned_fraction_tick,
                                 GINT_TO_POINTER((gint)(fraction * 100)), NULL);
}

static void set_view_type(ShellViewType viewtype, gboolean reload)
{
    gboolean type_changed = FALSE;
    if (viewtype != shell->view_type)
        type_changed = TRUE;

    if (viewtype >= SHELL_VIEW_N_VIEWS)
        viewtype = SHELL_VIEW_NORMAL;

    shell->normalize_percentage = TRUE;
    shell->view_type = viewtype;
    shell->_order_type = SHELL_ORDER_DESCENDING;

    /* reset to the default view columns */
    if (!reload) {
      gtk_column_view_column_set_visible(shell->info_tree->col_extra1, FALSE);
      gtk_column_view_column_set_visible(shell->info_tree->col_extra2, FALSE);
      gtk_column_view_column_set_visible(shell->info_tree->col_progress, FALSE);
      gtk_column_view_column_set_visible(shell->info_tree->col_value, TRUE);
    }

    close_note(NULL, NULL);
    detail_view_clear(shell->detail_view);

    switch (viewtype) {
    default:
    case SHELL_VIEW_NORMAL:
        gtk_widget_set_visible(shell->info_tree->scroll, TRUE);
        gtk_widget_set_visible(shell->notebook, FALSE);

        if (!reload)
            info_tree_set_headers_visible(FALSE);
        break;
    case SHELL_VIEW_DUAL:
        gtk_widget_set_visible(shell->info_tree->scroll, TRUE);
        gtk_notebook_set_current_page(GTK_NOTEBOOK(shell->notebook), 1);
        gtk_widget_set_visible(shell->notebook, TRUE);

        if (type_changed)
            set_vpaned_fraction(0.5f);
        break;
    case SHELL_VIEW_LOAD_GRAPH:
        gtk_widget_set_visible(shell->info_tree->scroll, TRUE);
        gtk_notebook_set_current_page(GTK_NOTEBOOK(shell->notebook), 0);
        gtk_widget_set_visible(shell->notebook, TRUE);
        live_graph_clear(LIVE_GRAPH(shell->loadgraph));

        if (type_changed)
            set_vpaned_fraction(0.75f);
        break;
    case SHELL_VIEW_PROGRESS_DUAL:
	gtk_widget_set_visible(shell->notebook, TRUE);

	gtk_notebook_set_current_page(GTK_NOTEBOOK(shell->notebook), 1);
	/* fallthrough */
    case SHELL_VIEW_PROGRESS:
        gtk_widget_set_visible(shell->info_tree->scroll, TRUE);

	if (!reload) {
            gtk_column_view_column_set_visible(shell->info_tree->col_progress, TRUE);
            gtk_column_view_column_set_visible(shell->info_tree->col_value, FALSE);
        }

	if (viewtype == SHELL_VIEW_PROGRESS)
		gtk_widget_set_visible(shell->notebook, FALSE);
	break;
    case SHELL_VIEW_DETAIL:
        gtk_notebook_set_current_page(GTK_NOTEBOOK(shell->notebook), 1);

        gtk_widget_set_visible(shell->notebook, TRUE);
        gtk_widget_set_visible(shell->info_tree->scroll, FALSE);
    }

    /* Search only makes sense on the list views; refresh the widgets here
     * instead of polling for a view type change. */
    update_search_widgets_state();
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
            ShellFieldUpdate *fu = g_new0(ShellFieldUpdate, 1);
            ShellFieldUpdateSource *sfutbl;
            gint ms;

            ms = g_key_file_get_integer(key_file, group, key, NULL);

            /* Old style used just the label which has to be checked by translating it,
             * and potentially could by ambiguous.
             * New style can use tag or label. If new style including a tag,
             * send both tag and label and let the hi_get_field() function use
             * key_get_components() to split it. */
            const gchar *chk = g_utf8_strchr(key, -1, '$');
            fu->field_name = g_strdup(key_is_flagged(chk) ? chk : chk + 1);
            fu->entry = entry;
            sfutbl = g_new0(ShellFieldUpdateSource, 1);
            sfutbl->source_id = g_timeout_add(ms, update_field, fu);
            sfutbl->sfu = fu;

            update_sfusrc = g_slist_prepend(update_sfusrc, sfutbl);
        } else if (g_str_equal(key, "NormalizePercentage")) {
            shell->normalize_percentage =
                g_key_file_get_boolean(key_file, group, key, NULL);
        } else if (g_str_equal(key, "ReloadInterval")) {
            gint ms;

            ms = g_key_file_get_integer(key_file, group, key, NULL);

            g_timeout_add(ms, reload_section, entry);
        } else if (g_str_equal(key, "RescanInterval")) {
            gint ms;

            ms = g_key_file_get_integer(key_file, group, key, NULL);

            g_timeout_add(ms, rescan_section, entry);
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
                                ShellModuleEntry *entry,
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

        g_list_store_append(info->rows, hrow);
        g_object_unref(hrow);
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
            values = g_new0(gchar*, 2);
            values[0] = g_key_file_get_string(key_file, group, key, NULL);
            if (values[0]) {
                vcount = 1;
            } else {
                g_strfreev(values);
                continue;
            }
        }

        if (entry->fieldfunc && values[0] && g_str_equal(values[0], "...")) {
            g_free(values[0]);
            values[0] = entry->fieldfunc(key);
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

        g_list_store_append(info->rows, row);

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

        g_object_unref(row);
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

	if (minv - maxv < 0.001)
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

void shell_set_note_from_entry(ShellModuleEntry * entry)
{
    if (entry->notefunc) {
        const gchar *note = module_entry_get_note(entry);

	if (note) {
	    gtk_label_set_markup(GTK_LABEL(shell->note->label), note);
	    gtk_widget_set_visible(shell->note->box, TRUE);
	} else {
	    gtk_widget_set_visible(shell->note->box, FALSE);
	}
    } else {
	gtk_widget_set_visible(shell->note->box, FALSE);
    }
}

void shell_clear_field_updates(void)
{
    if (update_sfusrc) {
        GSList *sfusrc;

        for (sfusrc = update_sfusrc; sfusrc; sfusrc = sfusrc->next) {
            ShellFieldUpdateSource *src =
                (ShellFieldUpdateSource *) sfusrc->data;
            g_source_remove(src->source_id);
            g_free(src->sfu->field_name);
            g_free(src->sfu);
            g_free(src);
        }

        g_slist_free(update_sfusrc);
        update_sfusrc = NULL;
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

    (void)entry;

    info->natural_sort_columns = 0;
    info->nosort_columns = 0;
    info->date_sort_columns = 0;
    info->default_sort_column = -1;
    info->default_sort_order = GTK_SORT_ASCENDING;
    if (!reload)
        info->next_group_index = 0;

    /* Sorting stays off while the rows are being added: one sort at the end is
     * all it takes. */
    gtk_sort_list_model_set_sorter(info->sort, NULL);
    g_list_store_remove_all(info->rows);
    info_tree_set_headers_visible(FALSE);

    if (!reload) {
        gtk_column_view_column_set_visible(info->col_extra1, FALSE);
        gtk_column_view_column_set_visible(info->col_extra2, FALSE);
        gtk_column_view_column_set_visible(info->col_progress, FALSE);
        gtk_column_view_column_set_visible(info->col_value, TRUE);
    }

    for (i = 0; groups[i]; i++) {
        gchar **keys = g_key_file_get_keys(key_file, groups[i], NULL, NULL);

        if (key_is_flagged(groups[i]))
            group_handle_special(key_file, entry, groups[i], keys);
        else
            group_handle_normal(key_file, entry, groups[i], keys, ngroups);

        g_strfreev(keys);
    }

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

    gtk_sort_list_model_set_sorter(info->sort, info_tree_new_sorter(info));
}

static gboolean detail_activate_link (GtkLabel *label, gchar *uri, gpointer user_data) {
    if (g_str_has_prefix(uri, "http://") || g_str_has_prefix(uri, "https://")) {
         return uri_open(uri);
    }
    return false;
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

static void module_selected_show_info_detail(GKeyFile *key_file,
                                             ShellModuleEntry *entry,
                                             gchar **groups)
{
    gint i;

    detail_view_clear(shell->detail_view);

    for (i = 0; groups[i]; i++) {
        gsize nkeys;
        gchar **keys = g_key_file_get_keys(key_file, groups[i], &nkeys, NULL);
        gchar *group_label = g_strdup(groups[i]);
        strend(group_label, '#');

        if (entry && groups[i][0] == '$') {
            group_handle_special(key_file, entry, groups[i], keys);
        } else {
            gchar *tmp = g_strdup_printf("<b>%s</b>", group_label);
            GtkWidget *label = gtk_label_new(tmp);
            gtk_label_set_use_markup(GTK_LABEL(label), TRUE);
            GtkWidget *frame = gtk_frame_new(NULL);
            gtk_frame_set_label_widget(GTK_FRAME(frame), label);
            g_free(tmp);

            gtk_widget_set_margin_start(frame, 6);
            gtk_widget_set_margin_end(frame, 6);
            gtk_widget_set_margin_top(frame, 6);
            gtk_widget_set_margin_bottom(frame, 6);
            gtk_box_append(GTK_BOX(shell->detail_view->view), frame);

            GtkWidget *table = gtk_grid_new();
            gtk_grid_set_row_spacing(GTK_GRID(table), 4);
            gtk_grid_set_column_spacing(GTK_GRID(table), 6);
            gtk_widget_set_margin_start(table, 4);
            gtk_widget_set_margin_end(table, 4);
            gtk_widget_set_margin_top(table, 4);
            gtk_widget_set_margin_bottom(table, 4);
            gtk_frame_set_child(GTK_FRAME(frame), table);

            gint j, a = 0;
            for (j = 0; keys[j]; j++) {
                gchar *key_markup;
                gchar *value;
                gchar *name=NULL, *lbl=NULL, *tag=NULL, *flags=NULL;
                key_get_components(keys[j], &flags, &tag, &name, &lbl, NULL);

                value = g_key_file_get_string(key_file, groups[i], keys[j], NULL);

                if (entry && entry->fieldfunc && value && g_str_equal(value, "...")) {
                    g_free(value);
                    value = entry->fieldfunc(keys[j]);
                }

                gboolean has_ven = key_value_has_vendor_string(flags);
                const Vendor *v = has_ven ? vendor_match(value, NULL) : NULL;

                if(params.darkmode){
                    key_markup = g_strdup_printf("<span color=\"#8af\">%s</span>", lbl);
		} else {
                    key_markup = g_strdup_printf("<span color=\"#24f\">%s</span>", lbl);
		}

                GtkWidget *key_label = gtk_label_new(key_markup);
                gtk_label_set_use_markup(GTK_LABEL(key_label), TRUE);
                gtk_label_set_xalign(GTK_LABEL(key_label), 1.0f);
                gtk_label_set_yalign(GTK_LABEL(key_label), 0.5f);

                GtkWidget *value_label = gtk_label_new(value);
                gtk_label_set_use_markup(GTK_LABEL(value_label), TRUE);
                gtk_label_set_selectable(GTK_LABEL(value_label), TRUE);
                gtk_label_set_xalign(GTK_LABEL(value_label), 0.0f);
                gtk_label_set_yalign(GTK_LABEL(value_label), 0.5f);

                GtkWidget *value_icon = gtk_image_new();

                GtkWidget *value_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
                gtk_box_append(GTK_BOX(value_box), value_icon);
                gtk_box_append(GTK_BOX(value_box), value_label);
                gtk_widget_set_hexpand(value_box, TRUE);

                g_signal_connect(key_label, "activate-link", G_CALLBACK(detail_activate_link), NULL);
                g_signal_connect(value_label, "activate-link", G_CALLBACK(detail_activate_link), NULL);

                gtk_grid_attach(GTK_GRID(table), key_label, 0, j + a, 1, 1);
                gtk_grid_attach(GTK_GRID(table), value_box, 1, j + a, 1, 1);

                if (v) {
                    a++; /* insert a row */
                    gchar *vendor_markup = vendor_info_markup(v);
                    GtkWidget *vendor_label = gtk_label_new(vendor_markup);
                    gtk_label_set_use_markup(GTK_LABEL(vendor_label), TRUE);
                    gtk_label_set_selectable(GTK_LABEL(vendor_label), TRUE);
                    gtk_label_set_xalign(GTK_LABEL(vendor_label), 0.0f);
                    gtk_label_set_yalign(GTK_LABEL(vendor_label), 0.5f);
                    g_signal_connect(vendor_label, "activate-link", G_CALLBACK(detail_activate_link), NULL);
                    GtkWidget *vendor_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
                    gtk_box_append(GTK_BOX(vendor_box), vendor_label);
                    gtk_widget_set_hexpand(vendor_box, TRUE);
                    gtk_grid_attach(GTK_GRID(table), vendor_box, 1, j + a, 1, 1);
                    g_free(vendor_markup);
                }

                struct UpdateTableItem *item = g_new0(struct UpdateTableItem, 1);
                item->widget = g_object_ref(value_box);

                if (tag) {
                    g_hash_table_insert(update_tbl, tag, item);
		    g_free(name);
                } else {
                    g_hash_table_insert(update_tbl, name, item);
		    g_free(tag);
                }

                //g_free(tag);
                //g_free(name);
                g_free(flags);
                g_free(lbl);
                g_free(value);
                g_free(key_markup);
            }

        }

        g_strfreev(keys);
        g_free(group_label);

        /* disable right-click context menus for all new widgets  */
        disable_context_menus(GTK_WIDGET(shell->detail_view->view));
    }
}

static void
module_selected_show_info(ShellModuleEntry *entry, gboolean reload)
{
    gsize ngroups;
    gint i;

    module_entry_scan(entry);
    shell_clear_field_updates();
    if (!reload) {
        /* recreate the iter hash table */
        h_hash_table_remove_all(update_tbl);
    }

    /* Keep the column view inert for the whole rebuild; see info_tree_freeze(). */
    info_tree_freeze();

    GKeyFile *key_file = g_key_file_new();
    gchar *key_data = module_entry_function(entry);

    g_key_file_load_from_data(key_file, key_data, strlen(key_data), 0, NULL);
    set_view_type(g_key_file_get_integer(key_file, "$ShellParam$",
                                         "ViewType", NULL), reload);

    gchar **groups = g_key_file_get_groups(key_file, &ngroups);

    for (i = 0; groups[i]; i++) {
	if (groups[i][0] == '$')
	    ngroups--;
    }

    if (shell->view_type == SHELL_VIEW_DETAIL) {
        module_selected_show_info_detail(key_file, entry, groups);
    } else {
        module_selected_show_info_list(key_file, entry, groups, ngroups, reload);
    }

    g_strfreev(groups);
    g_key_file_free(key_file);
    g_free(key_data);

    switch (shell->view_type) {
    case SHELL_VIEW_PROGRESS_DUAL:
    case SHELL_VIEW_PROGRESS:
        update_progress();
        break;
    default:
        break;
    }

    shell_set_note_from_entry(entry);

    //Scroll to selected item or first
    if(entry->flags & MODULE_FLAG_BENCHMARK){
	select_marked_or_first_item(NULL);
        g_idle_add(select_marked_or_first_item, NULL);
        g_idle_add(select_marked_or_first_item, NULL);
    } else {
        if((shell->view_type==SHELL_VIEW_DUAL)||(shell->view_type==SHELL_VIEW_LOAD_GRAPH)||(shell->view_type==SHELL_VIEW_PROGRESS_DUAL)){
	    select_marked_or_first_item(NULL);
	}
    }

    info_tree_thaw();
}

static void info_selected_show_extra(const gchar *tag)
{
    if (!tag || !shell->selected->morefunc)
        return;

    GKeyFile *key_file = g_key_file_new();
    gchar *key_data = shell->selected->morefunc((gchar *)tag);
    gchar **groups;

    g_key_file_load_from_data(key_file, key_data, strlen(key_data), 0, NULL);
    groups = g_key_file_get_groups(key_file, NULL);

    module_selected_show_info_detail(key_file, NULL, groups);

    g_strfreev(groups);
    g_key_file_free(key_file);
    g_free(key_data);
}

static gchar *detail_view_clear_value(gchar *value)
{
     GKeyFile *keyfile;
     gchar *return_value;

     keyfile = g_key_file_new();
     if (!value) return_value = g_strdup("");
     else
     if (g_key_file_load_from_data(keyfile, value,
                                   strlen(value), 0, NULL)) {
          gchar **groups;
          gint group;

          return_value = g_strdup("");

          groups = g_key_file_get_groups(keyfile, NULL);
          for (group = 0; groups[group]; group++) {
               gchar **keys;
               gint key;

               keys = g_key_file_get_keys(keyfile, groups[group], NULL, NULL);
               for (key = 0; keys[key]; key++) {
                  gchar *temp = keys[key];

                  if (*temp == '$') {
                     temp++;
                     while (*temp && *temp != '$')
                        temp++;
                     temp++;

                     return_value = h_strdup_cprintf("%s\n", return_value, temp);
                  } else {
                     g_free(return_value);
                     return_value = g_key_file_get_string(keyfile, groups[group],
                                                          keys[key], NULL);
                  }
               }

               g_strfreev(keys);
          }

          g_strfreev(groups);
     } else {
          return_value = g_strdup(value);
     }

     g_key_file_free(keyfile);

     return g_strstrip(return_value);
}

static void detail_view_add_item(DetailView *detail_view,
                                 gchar *icon,
                                 gchar *name,
                                 gchar *value)
{
    GtkWidget *frame;
    GtkWidget *frame_label_box;
    GtkWidget *frame_image;
    GtkWidget *frame_label;
    GtkWidget *content;
    GtkWidget *frame_box;
    gchar *temp;

    (void)detail_view;

    temp = detail_view_clear_value(value);

    /* creates the frame */
    frame = gtk_frame_new(NULL);

    frame_label_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    frame_image = icon_cache_get_image(icon);
    frame_label = gtk_label_new(name);
    gtk_label_set_use_markup(GTK_LABEL(frame_label), TRUE);
    gtk_box_append(GTK_BOX(frame_label_box), frame_image);
    gtk_box_append(GTK_BOX(frame_label_box), frame_label);

    content = gtk_label_new(temp);
    gtk_label_set_xalign(GTK_LABEL(content), 0.0);
    gtk_label_set_yalign(GTK_LABEL(content), 0.5);

    frame_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_widget_set_margin_start(frame_box, 48);
    gtk_box_append(GTK_BOX(frame_box), content);
    gtk_frame_set_child(GTK_FRAME(frame), frame_box);

    gtk_frame_set_label_widget(GTK_FRAME(frame), frame_label_box);

    /* pack the item on the detail_view screen */
    gtk_widget_set_margin_start(frame, 4);
    gtk_widget_set_margin_end(frame, 4);
    gtk_widget_set_margin_top(frame, 4);
    gtk_widget_set_margin_bottom(frame, 4);
    gtk_box_append(GTK_BOX(shell->detail_view->view), frame);

    g_free(temp);
}

static void detail_view_create_header(DetailView *detail_view,
                                        gchar *title)
{
    GtkWidget *header;
    gchar *temp;

    (void)detail_view;

    temp = g_strdup_printf(_("<b>%s \342\206\222 Summary</b>"), title);

    header = gtk_label_new(temp);
    gtk_label_set_use_markup(GTK_LABEL(header), TRUE);
    gtk_label_set_xalign(GTK_LABEL(header), 0.0f);
    gtk_widget_add_css_class(header, "title-4");

    gtk_widget_set_margin_start(header, 4);
    gtk_widget_set_margin_end(header, 4);
    gtk_widget_set_margin_top(header, 4);
    gtk_widget_set_margin_bottom(header, 4);
    gtk_box_append(GTK_BOX(shell->detail_view->view), header);

    g_free(temp);
}

static void shell_show_detail_view(void)
{
    GKeyFile *keyfile;
    gchar *detail;

    /* set_view_type() below flips column visibility; keep the view inert. */
    info_tree_freeze();
    set_view_type(SHELL_VIEW_DETAIL, FALSE);
    detail_view_clear(shell->detail_view);
    detail_view_create_header(shell->detail_view, shell->selected_module->name);

    keyfile = g_key_file_new();
    detail = shell->selected_module->summaryfunc();

    if (g_key_file_load_from_data(keyfile, detail,
                                  strlen(detail), 0, NULL)) {
         gchar **groups;
         gint group;

         groups = g_key_file_get_groups(keyfile, NULL);

         for (group = 0; groups[group]; group++) {
             gchar *icon=NULL, *method=NULL, *method_result=NULL;

             shell_status_pulse();

             icon = g_key_file_get_string(keyfile, groups[group], "Icon", NULL);
             method = g_key_file_get_string(keyfile, groups[group], "Method", NULL);
             if (method) {
                  method_result = module_call_method(method);
             } else {
                  method_result = g_strdup("N/A");
             }

             detail_view_add_item(shell->detail_view,
                                    icon, groups[group], method_result);
             shell_status_pulse();

             g_free(icon);
             g_free(method);
             g_free(method_result);
         }

         g_strfreev(groups);
    } else {
         DEBUG("error while parsing detail_view");
         set_view_type(SHELL_VIEW_NORMAL, FALSE);
    }

    g_free(detail);
    g_key_file_free(keyfile);

    /* disable right-click context menus for all new widgets  */
    disable_context_menus(GTK_WIDGET(shell->detail_view->view));
    info_tree_thaw();
    shell_view_set_enabled(TRUE);
}

static void module_selected(gpointer data)
{
    HiTreeItem *item;
    ShellModuleEntry *entry;
    static ShellModuleEntry *current = NULL;
    static gchar *current_module_name = NULL;
    static gboolean updating = FALSE;

    (void)data;

    /* The selection model is the flattened sidebar tree, so the selected item
       is a GtkTreeListRow; if there is no selection, silently return. */
    GtkTreeListRow *row =
        GTK_TREE_LIST_ROW(gtk_single_selection_get_selected_item(shell->tree->selection));
    if (!row)
        return;

    item = HI_TREE_ITEM(gtk_tree_list_row_get_item(row));

    /* Mark the previously selected module as "unselected"; this is used to kill
       the update timeout. */
    if (current)
        current->selected = FALSE;

    if (updating) {
        g_object_unref(item);
        return;
    }

    updating = TRUE;

    shell->selected_module = hi_tree_item_get_module(item);

    gboolean module_changed = FALSE;

    if (shell->selected_module && shell->selected_module->name) {
        if (!current_module_name) {
            /* assume module changed at first time */
            module_changed = TRUE;
            current_module_name = g_strdup(shell->selected_module->name);
        } else if (strcmp(current_module_name, shell->selected_module->name) != 0) {
            module_changed = TRUE;
            g_free(current_module_name);
            current_module_name = g_strdup(shell->selected_module->name);
        }
    }

    /* Get the current selection and shows its related info */
    entry = hi_tree_item_get_entry(item);
    if (entry && !entry->selected) {
        gchar *title = NULL;

        shell_status_set_enabled(TRUE);
        shell_status_update(_("Updating..."));
        entry->selected = TRUE;
        shell->selected = entry;
        module_selected_show_info(entry, FALSE);

        if (!(entry->flags & MODULE_FLAG_BENCHMARK))
            SCROLL_SET_VALUE(info_tree, vadjustment, 0.0);
        SCROLL_SET_VALUE(info_tree, hadjustment, 0.0);

        if (shell->view_type == SHELL_VIEW_DETAIL || shell->view_type == SHELL_VIEW_DUAL) {
            SCROLL_SET_VALUE(detail_view, vadjustment, 0.0);
            SCROLL_SET_VALUE(detail_view, hadjustment, 0.0);
        }

        title = g_strdup_printf("%s - %s", shell->selected_module->name, entry->name);
        shell_set_title(shell, title);
        g_free(title);

        shell_action_set_enabled(HI_ACT_REFRESH, TRUE);
        shell_action_set_enabled(HI_ACT_COPY, TRUE);
        shell_status_set_enabled(FALSE);

        /* clear search text when module changes */
        if (module_changed && shell->search_entry) {
            gtk_editable_set_text(GTK_EDITABLE(shell->search_entry), "");
        }
    } else {
        shell_status_set_enabled(TRUE);
        shell_set_title(shell, NULL);
        shell_action_set_enabled(HI_ACT_REFRESH, FALSE);
        shell_action_set_enabled(HI_ACT_COPY, FALSE);

        g_list_store_remove_all(shell->info_tree->rows);
        info_tree_freeze();
        set_view_type(SHELL_VIEW_NORMAL, FALSE);

        if (shell->selected_module && shell->selected_module->summaryfunc) {
            shell_show_detail_view();
        }
        info_tree_thaw();
        shell_status_set_enabled(FALSE);
    }

    current = entry;
    updating = FALSE;
    g_object_unref(item);
}

static void info_selected(GObject *selection, GParamSpec *pspec, gpointer data)
{
    ShellInfoTree *info = data;
    HiInfoRow *row;
    char *mi_tag;

    (void)pspec;

    row = HI_INFO_ROW(gtk_single_selection_get_selected_item(info->selection));

    if (shell->view_type == SHELL_VIEW_LOAD_GRAPH && shell->loadgraph)
        live_graph_clear(LIVE_GRAPH(shell->loadgraph));

    /* A group heading carries no data, so it counts as "nothing selected". */
    if (row != NULL && hi_info_row_is_group(row))
        row = NULL;

    /* The progress view has nothing to show underneath the bar. */
    if (shell->view_type == SHELL_VIEW_PROGRESS) {
        gtk_single_selection_set_selected(info->selection, GTK_INVALID_LIST_POSITION);
        return;
    }

    if (row == NULL)
        return;

    mi_tag = key_mi_tag(hi_info_row_get_data(row));
    info_selected_show_extra(mi_tag);
    g_free(mi_tag);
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
    gtk_sort_list_model_set_sorter(info->sort, info_tree_new_sorter(info));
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
    gtk_column_view_column_set_fixed_width(info->col_progress, 300);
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
    info_tree_context_menu_new(info->view, info->view);

    info->scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_has_frame(GTK_SCROLLED_WINDOW(info->scroll), TRUE);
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

/* Sidebar rows are HiTreeItem objects: the top level lists the modules and
 * every module row owns a GListStore of its entries.  GtkTreeListModel
 * flattens the two levels for GtkListView, and GtkTreeExpander draws the
 * disclosure triangle.  The child model factory lives in shellrows.c because
 * the report dialog builds a second GtkTreeListModel over the same rows. */
static void sidebar_row_setup(GtkSignalListItemFactory * f, GtkListItem * li,
                              gpointer data)
{
    (void)f;
    (void)data;

    GtkWidget *expander = gtk_tree_expander_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);

    gtk_widget_set_hexpand(box, TRUE);
    gtk_box_append(GTK_BOX(box), gtk_image_new());
    gtk_box_append(GTK_BOX(box), gtk_label_new(NULL));
    gtk_tree_expander_set_child(GTK_TREE_EXPANDER(expander), box);

    gtk_list_item_set_child(li, expander);
}

static void sidebar_row_bind(GtkSignalListItemFactory * f, GtkListItem * li,
                             gpointer data)
{
    (void)f;
    (void)data;

    GtkTreeListRow *row = GTK_TREE_LIST_ROW(gtk_list_item_get_item(li));
    HiTreeItem *item = HI_TREE_ITEM(gtk_tree_list_row_get_item(row));
    GtkWidget *expander = gtk_list_item_get_child(li);
    GtkWidget *box = gtk_tree_expander_get_child(GTK_TREE_EXPANDER(expander));
    GtkWidget *image = gtk_widget_get_first_child(box);
    GtkWidget *label = gtk_widget_get_next_sibling(image);

    gtk_tree_expander_set_list_row(GTK_TREE_EXPANDER(expander), row);
    gtk_image_set_pixel_size(GTK_IMAGE(image), 16);
    GdkPaintable *icon = hi_tree_item_get_icon(item);
    if (icon)
        gtk_image_set_from_paintable(GTK_IMAGE(image), icon);
    else
        gtk_image_set_from_icon_name(GTK_IMAGE(image),
                                     "application-x-executable-symbolic");
    gtk_label_set_markup(GTK_LABEL(label), hi_tree_item_get_markup(item));
    g_object_unref(item);
}

static void sidebar_row_unbind(GtkSignalListItemFactory * f, GtkListItem * li,
                               gpointer data)
{
    (void)f;
    (void)data;

    GtkWidget *expander = gtk_list_item_get_child(li);
    GtkWidget *box = expander ? gtk_tree_expander_get_child(GTK_TREE_EXPANDER(expander)) : NULL;

    if (box)
        gtk_image_set_from_paintable(GTK_IMAGE(gtk_widget_get_first_child(box)), NULL);
}

static void sidebar_selection_changed(GObject * sel, GParamSpec * pspec,
                                      gpointer data)
{
    (void)sel;
    (void)pspec;
    (void)data;

    module_selected(NULL);
}

/* GtkListView binds no key to row activation, so Return and KP_Enter are
 * wired to list.activate-item by hand.  A key controller is used rather than
 * a shortcut because the action needs the current selection as its argument. */
static gboolean sidebar_key_pressed(GtkEventControllerKey * ctrl,
                                    guint keyval, guint keycode,
                                    GdkModifierType state, gpointer data)
{
    (void)ctrl;
    (void)keycode;
    (void)data;

    if (keyval != GDK_KEY_Return && keyval != GDK_KEY_KP_Enter)
        return FALSE;

    /* Ctrl+Return is the tree expander's "toggle expand"; leave it alone. */
    if (state & GDK_CONTROL_MASK)
        return FALSE;

    if (gtk_single_selection_get_selected(shell->tree->selection) ==
        GTK_INVALID_LIST_POSITION)
        return FALSE;

    gtk_widget_activate_action(shell->tree->view, "list.activate-item", "u",
        gtk_single_selection_get_selected(shell->tree->selection));

    return TRUE;
}

static void sidebar_add_activate_binding(GtkWidget * view)
{
    GtkEventController *keys = gtk_event_controller_key_new();

    g_signal_connect(keys, "key-pressed", G_CALLBACK(sidebar_key_pressed), NULL);
    gtk_widget_add_controller(view, keys);
}

static void sidebar_row_activated(GtkListView * view, guint position,
                                  gpointer data)
{
    (void)view;
    (void)data;

    /* A group heading owns no module; activating it just toggles the section. */
    GtkTreeListRow *row = gtk_tree_list_model_get_child_row(
        GTK_TREE_LIST_MODEL(shell->tree->model), position);
    if (row == NULL)
        return;

    if (gtk_tree_list_row_is_expandable(row))
        gtk_tree_list_row_set_expanded(row,
            !gtk_tree_list_row_get_expanded(row));
    else
        module_selected(NULL);

    g_object_unref(row);
}

static ShellTree *tree_new()
{
    ShellTree *shelltree;
    GtkWidget *scroll, *view;
    GtkListItemFactory *factory;

    shelltree = g_new0(ShellTree, 1);

    scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_has_frame(GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
				   GTK_POLICY_NEVER,
				   GTK_POLICY_AUTOMATIC);

    shelltree->items = g_list_store_new(HI_TYPE_TREE_ITEM);
    /* gtk_tree_list_model_new() takes a ref, but the store is also handed to
     * the report dialog, so keep a reference of our own. */
    shelltree->model = gtk_tree_list_model_new(
        G_LIST_MODEL(g_object_ref(shelltree->items)),
        FALSE, TRUE, hi_tree_item_child_model, NULL, NULL);
    shelltree->selection = gtk_single_selection_new(G_LIST_MODEL(shelltree->model));
    /* A module row carries no information of its own. */
    gtk_single_selection_set_autoselect(shelltree->selection, FALSE);

    factory = gtk_signal_list_item_factory_new();
    g_signal_connect(factory, "setup", G_CALLBACK(sidebar_row_setup), NULL);
    g_signal_connect(factory, "bind", G_CALLBACK(sidebar_row_bind), NULL);
    g_signal_connect(factory, "unbind", G_CALLBACK(sidebar_row_unbind), NULL);

    /* gtk_list_view_new() consumes both the model and the factory refs. */
    view = gtk_list_view_new(GTK_SELECTION_MODEL(shelltree->selection), factory);
    gtk_list_view_set_show_separators(GTK_LIST_VIEW(view), TRUE);
    /* single-click-activate is deliberately left off: GTK also selects a row
     * when the pointer merely enters it, which made the sidebar switch modules
     * on hover.  A plain click still selects, and Return activates. */
    gtk_list_view_set_tab_behavior(GTK_LIST_VIEW(view), GTK_LIST_TAB_ITEM);
    sidebar_add_activate_binding(view);
    g_signal_connect(view, "activate", G_CALLBACK(sidebar_row_activated), NULL);

    g_signal_connect(shelltree->selection, "notify::selected",
                     G_CALLBACK(sidebar_selection_changed), NULL);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), view);

    shelltree->scroll = scroll;
    shelltree->view = view;
    shelltree->modules = NULL;

    return shelltree;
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
