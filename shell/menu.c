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
 *    You should received a copy of the GNU General Public License
 *    along with this program; if not, write to the Free Software
 *    Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301 USA
 */

/*
 * Window actions, header bar and search bar.
 *
 * Every user command is a GAction on the application window ("win.*"). The
 * menu is a declarative GMenu model, so menu items, header bar buttons and
 * keyboard accelerators all follow action state and enabled-ness for free.
 */

#include <gtk/gtk.h>

#include "config.h"
#include "hardinfo.h"
#include "shell.h"
#include "menu.h"
#include "shellapp.h"
#include "callbacks.h"

/* ── simple callbacks ────────────────────────────────────────────────────── */

static void act_refresh(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)p; (void)d;
    cb_refresh();
}

static void act_report(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)p; (void)d;
    cb_generate_report();
}

static void act_sync(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)p; (void)d;
    cb_sync_manager();
}

static void act_quit(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)p; (void)d;
    cb_quit();
}

static void act_website(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)p; (void)d;
    cb_open_web_page();
}

static void act_help(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)p; (void)d;
    cb_open_help_page();
}

static void act_updates(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)p; (void)d;
    cb_open_updates_page();
}

static void act_report_bug(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)p; (void)d;
    cb_report_bug();
}

static void act_about(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)p; (void)d;
    cb_about();
}

static void act_copy(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)p; (void)d;
    shell_copy_selection_to_clipboard();
}

/* ── stateful callbacks ──────────────────────────────────────────────────── */

/* Reads the boolean state, hands the flipped value to @apply and stores it.
 * Boolean stateful actions without a parameter type are not toggled by GTK
 * itself, so the flip happens here. */
static void toggle_stateful(GSimpleAction *action, void (*apply)(gboolean, gpointer),
                            gpointer data)
{
    GVariant *state = g_action_get_state(G_ACTION(action));
    GVariant *next = g_variant_new_boolean(!g_variant_get_boolean(state));

    g_simple_action_set_state(action, next);
    g_variant_unref(state);

    apply(g_variant_get_boolean(next), data);
}

static void side_pane_apply(gboolean visible, gpointer data)
{
    (void)data;
    adw_overlay_split_view_set_show_sidebar(ADW_OVERLAY_SPLIT_VIEW(shell_get_main_shell()->split), visible);
}

static void sync_startup_apply(gboolean enabled, gpointer data)
{
    (void)data;
    cb_sync_on_startup(enabled);
}

static void act_side_pane(GSimpleAction *action, GVariant *param, gpointer d)
{
    (void)param;
    toggle_stateful(action, side_pane_apply, d);
}

static void act_sync_startup(GSimpleAction *action, GVariant *param, gpointer d)
{
    (void)param;
    toggle_stateful(action, sync_startup_apply, d);
}

static void act_pages(GSimpleAction *action, GVariant *param, gpointer data)
{
    Shell *shell = data;
    adw_overlay_split_view_set_show_sidebar(ADW_OVERLAY_SPLIT_VIEW(shell->split), TRUE);
    gtk_widget_grab_focus(shell->filter);
}

static void act_search(GSimpleAction *action, GVariant *param, gpointer data)
{
    Shell *shell = data;
    GtkSearchBar *bar = GTK_SEARCH_BAR(shell->search_bar);
    gtk_search_bar_set_search_mode(bar, TRUE);
    gtk_widget_grab_focus(shell->search_entry);
}

/* ── menu model ──────────────────────────────────────────────────────────── */

static GMenuModel *build_menu_model(void)
{
    GMenu *menu = g_menu_new();
    GMenu *view, *help;

    g_menu_append(menu, _("_Generate Report"), "win." HI_ACT_REPORT);
    g_menu_append(menu, _("_Download Data…"), "win." HI_ACT_SYNC);
    g_menu_append(menu, _("_Copy to Clipboard"), "win." HI_ACT_COPY);
    g_menu_append(menu, _("Search _Pages"), "win.pages");

    view = g_menu_new();
    g_menu_append(view, _("_Refresh"), "win." HI_ACT_REFRESH);
    g_menu_append(view, _("Show _Side Pane"), "win." HI_ACT_SIDE_PANE);
    g_menu_append(view, _("_Search"), "win." HI_ACT_SEARCH);
    g_menu_append(view, _("Download Data on _Startup"), "win." HI_ACT_SYNC_STARTUP);
    g_menu_append_section(menu, NULL, G_MENU_MODEL(view));
    g_object_unref(view);

    help = g_menu_new();
    g_menu_append(help, _("Project _Website"), "win." HI_ACT_WEBSITE);
    g_menu_append(help, _("HardInfo2 User _Guide"), "win." HI_ACT_HELP);
    g_menu_append(help, _("Open in _Store"), "win." HI_ACT_UPDATES);
    g_menu_append(help, _("_Report bug"), "win." HI_ACT_REPORT_BUG);
    g_menu_append(help, _("_About System Information"), "win." HI_ACT_ABOUT);
    g_menu_append_section(menu, NULL, G_MENU_MODEL(help));
    g_object_unref(help);
    g_menu_append(menu, _("_Quit"), "win." HI_ACT_QUIT);

    return G_MENU_MODEL(menu);
}

/* ── header bar ──────────────────────────────────────────────────────────── */

static GtkWidget *header_button(const gchar *icon, const gchar *tooltip,
                                const gchar *action)
{
    GtkWidget *btn = gtk_button_new_from_icon_name(icon);

    gtk_widget_set_tooltip_text(btn, tooltip);
    gtk_widget_add_css_class(btn, "flat");
    gtk_actionable_set_action_name(GTK_ACTIONABLE(btn), action);

    return btn;
}

static GtkWidget *build_header_bar(Shell *shell)
{
    AdwHeaderBar *bar = ADW_HEADER_BAR(adw_header_bar_new());
    shell->title = adw_window_title_new(_("Overview"), NULL);
    adw_header_bar_set_title_widget(bar, shell->title);
    adw_header_bar_pack_start(bar, header_button("sidebar-show-symbolic", _("Toggle Sidebar"),
                                                 "win." HI_ACT_SIDE_PANE));
    GtkWidget *menu_btn = gtk_menu_button_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(menu_btn), "open-menu-symbolic");
    gtk_menu_button_set_primary(GTK_MENU_BUTTON(menu_btn), TRUE);
    gtk_widget_set_tooltip_text(menu_btn, _("Main Menu"));
    g_autoptr(GMenuModel) model = build_menu_model();
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(menu_btn), model);
    adw_header_bar_pack_end(bar, menu_btn);
    GtkWidget *search = header_button("system-search-symbolic", _("Find in Table"),
                                      "win." HI_ACT_SEARCH);
    g_object_bind_property(search, "sensitive", search, "visible", G_BINDING_SYNC_CREATE);
    adw_header_bar_pack_end(bar, search);
    adw_header_bar_pack_end(bar, header_button("view-refresh-symbolic", _("Refresh"),
                                               "win." HI_ACT_REFRESH));
    return GTK_WIDGET(bar);
}

/* ── search bar ──────────────────────────────────────────────────────────── */

static GtkWidget *build_search_bar(Shell *shell)
{
    GtkWidget *bar = gtk_search_bar_new();

    shell->search_entry = gtk_search_entry_new();
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(shell->search_entry), _("Find in table"));
    gtk_search_bar_set_child(GTK_SEARCH_BAR(bar), shell->search_entry);
    gtk_search_bar_connect_entry(GTK_SEARCH_BAR(bar), GTK_EDITABLE(shell->search_entry));
    gtk_search_bar_set_show_close_button(GTK_SEARCH_BAR(bar), TRUE);


    g_signal_connect(shell->search_entry, "activate", G_CALLBACK(on_search_clicked), NULL);

    return bar;
}

/* ── accelerators ────────────────────────────────────────────────────────── */

static void set_accel(GtkApplication *app, const gchar *detailed, const gchar *accel)
{
    const gchar *accels[] = { accel, NULL };

    gtk_application_set_accels_for_action(app, detailed, accels);
}

/* ── public API ──────────────────────────────────────────────────────────── */

GtkWidget *menu_init(Shell *shell)
{
    static const GActionEntry entries[] = {
        { "pages",             act_pages,         NULL, NULL,    NULL },
        { HI_ACT_REPORT,       act_report,       NULL, NULL,    NULL },
        { HI_ACT_SYNC,         act_sync,         NULL, NULL,    NULL },
        { HI_ACT_SYNC_STARTUP, act_sync_startup, NULL, "false", NULL },
        { HI_ACT_QUIT,         act_quit,         NULL, NULL,    NULL },
        { HI_ACT_REFRESH,      act_refresh,      NULL, NULL,    NULL },
        { HI_ACT_SIDE_PANE,    act_side_pane,    NULL, "true",  NULL },
        { HI_ACT_SEARCH,       act_search,       NULL, NULL,    NULL },
        { HI_ACT_COPY,         act_copy,         NULL, NULL,    NULL },
        { HI_ACT_UPDATE,       act_updates,      NULL, NULL,    NULL },
        { HI_ACT_ABOUT,        act_about,        NULL, NULL,    NULL },
        { HI_ACT_WEBSITE,      act_website,      NULL, NULL,    NULL },
        { HI_ACT_HELP,         act_help,         NULL, NULL,    NULL },
        { HI_ACT_UPDATES,      act_updates,      NULL, NULL,    NULL },
        { HI_ACT_REPORT_BUG,   act_report_bug,   NULL, NULL,    NULL },
    };

    g_return_val_if_fail(GTK_IS_WINDOW(shell->window), NULL);

    g_action_map_add_action_entries(G_ACTION_MAP(shell->window), entries,
                                    G_N_ELEMENTS(entries), shell);

    shell->search_bar = build_search_bar(shell);

    {
        GtkApplication *app = hardinfo_app_get();

        if (app) {
            set_accel(app, "win.pages", "<Control>k");
            set_accel(app, "win." HI_ACT_SIDE_PANE, "F9");
            set_accel(app, "win." HI_ACT_REPORT, "<Control>s");
            set_accel(app, "win." HI_ACT_REFRESH, "<Control>r");
            set_accel(app, "win." HI_ACT_QUIT, "<Control>q");
            set_accel(app, "win." HI_ACT_SEARCH, "<Control>f");
            set_accel(app, "win." HI_ACT_COPY, "<Control><Shift>c");
        }
    }

    return build_header_bar(shell);
}
