// SPDX-License-Identifier: GPL-2.0-or-later
#include "hardinfo.h"
#include "menu.h"

static const char *entry_icon(ShellModuleEntry *entry)
{
    static const struct { const char *file, *icon; } icons[] = {
        {"summary.svg", "view-list-symbolic"}, {"os.svg", "computer-symbolic"},
        {"security.svg", "security-high-symbolic"}, {"module.svg", "application-x-addon-symbolic"},
        {"boot.svg", "document-open-recent-symbolic"}, {"language.svg", "preferences-desktop-locale-symbolic"},
        {"memory.svg", "drive-multidisk-symbolic"}, {"filesystem.svg", "drive-harddisk-system-symbolic"},
        {"monitor.svg", "video-display-symbolic"}, {"environment.svg", "utilities-terminal-symbolic"},
        {"devel.svg", "applications-engineering-symbolic"}, {"users.svg", "system-users-symbolic"},
        {"processor.svg", "system-run-symbolic"}, {"gpu.svg", "video-display-symbolic"},
        {"usb.svg", "drive-removable-media-symbolic"}, {"firmware.svg", "software-update-available-symbolic"},
        {"printer.svg", "printer-symbolic"}, {"battery.svg", "battery-symbolic"},
        {"therm.svg", "power-profile-performance-symbolic"}, {"inputdevices.svg", "input-keyboard-symbolic"},
        {"hdd.svg", "drive-harddisk-symbolic"}, {"internet.svg", "web-browser-symbolic"},
        {"shares.svg", "folder-remote-symbolic"}, {"route.svg", "network-workgroup-symbolic"},
    };
    if (entry->flags & MODULE_FLAG_BENCHMARK)
        return "power-profile-performance-symbolic";
    for (guint i = 0; i < G_N_ELEMENTS(icons); i++)
        if (!g_strcmp0(icons[i].file, entry->icon_file))
            return icons[i].icon;
    if (entry->icon_file && g_str_has_prefix(entry->icon_file, "network"))
        return "network-wired-symbolic";
    return "preferences-system-symbolic";
}

static void selected(AdwSidebar *sidebar, GParamSpec *pspec, Shell *shell)
{
    AdwSidebarItem *item = adw_sidebar_get_selected_item(sidebar);
    if (!item || shell->closing)
        return;
    ShellModuleEntry *entry = g_object_get_data(G_OBJECT(item), "entry");
    if (entry != shell->selected)
        shell_navigate(entry);
}

static void activated(AdwSidebar *sidebar, guint index, Shell *shell)
{
    AdwOverlaySplitView *split = ADW_OVERLAY_SPLIT_VIEW(shell->split);
    if (adw_overlay_split_view_get_collapsed(split))
        adw_overlay_split_view_set_show_sidebar(split, FALSE);
}

static void filter_changed(GtkSearchEntry *entry, GtkStringFilter *filter)
{
    gtk_string_filter_set_search(filter, gtk_editable_get_text(GTK_EDITABLE(entry)));
}

static void first_match(GtkSearchEntry *entry, Shell *shell)
{
    AdwSidebar *sidebar = ADW_SIDEBAR(shell->sidebar);
    GtkFilter *filter = adw_sidebar_get_filter(sidebar);
    filter_changed(entry, GTK_STRING_FILTER(filter));
    for (guint i = 0; adw_sidebar_get_item(sidebar, i); i++) {
        AdwSidebarItem *item = adw_sidebar_get_item(sidebar, i);
        if (gtk_filter_match(filter, item)) {
            adw_sidebar_set_selected(sidebar, i);
            gtk_editable_set_text(GTK_EDITABLE(entry), "");
            gtk_widget_grab_focus(shell->sidebar);
            activated(sidebar, i, shell);
            return;
        }
    }
}

static void visibility_changed(AdwOverlaySplitView *split, GParamSpec *pspec, Shell *shell)
{
    shell_action_set_active(HI_ACT_SIDE_PANE, adw_overlay_split_view_get_show_sidebar(split));
}

void shell_navigation_init(Shell *shell)
{
    GtkWidget *view = adw_toolbar_view_new();
    GtkWidget *bar = adw_header_bar_new();
    shell->filter = gtk_search_entry_new();
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(shell->filter), _("Search pages"));
    /* A placeholder is not read by a screen reader and vanishes on input, so the
     * field needs a real accessible name. The tooltip names the shortcut too:
     * win.pages (Ctrl+K, see shell/menu.c) opens the pane and focuses this entry,
     * which is the only way to reach a page once the pane collapses. */
    gtk_accessible_update_property(GTK_ACCESSIBLE(shell->filter),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL, _("Search pages"), -1);
    g_autofree char *tip = g_markup_printf_escaped("%s\n<small>%s</small>",
                                                   _("Search pages"), "Ctrl+K");
    gtk_widget_set_tooltip_markup(shell->filter, tip);
    gtk_editable_set_width_chars(GTK_EDITABLE(shell->filter), 10);
    gtk_widget_set_hexpand(shell->filter, TRUE);
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(bar), shell->filter);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), bar);

    shell->sidebar = adw_sidebar_new();
    AdwSidebar *sidebar = ADW_SIDEBAR(shell->sidebar);
    GtkExpression *title_expr = gtk_property_expression_new(ADW_TYPE_SIDEBAR_ITEM, NULL, "title");
    g_autoptr(GtkStringFilter) filter = gtk_string_filter_new(title_expr);
    adw_sidebar_set_filter(sidebar, GTK_FILTER(filter));
    adw_sidebar_set_placeholder(sidebar, gtk_label_new(_("No matching pages")));
    g_signal_connect_object(shell->filter, "search-changed", G_CALLBACK(filter_changed), filter, 0);
    g_signal_connect(shell->filter, "activate", G_CALLBACK(first_match), shell);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), shell->sidebar);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(view), scroll);

    shell->split = adw_overlay_split_view_new();
    AdwOverlaySplitView *split = ADW_OVERLAY_SPLIT_VIEW(shell->split);
    adw_overlay_split_view_set_min_sidebar_width(split, 220);
    adw_overlay_split_view_set_max_sidebar_width(split, 280);
    adw_overlay_split_view_set_sidebar_width_fraction(split, 0.26);
    adw_overlay_split_view_set_sidebar(split, view);
    g_signal_connect(split, "notify::show-sidebar", G_CALLBACK(visibility_changed), shell);

    AdwBreakpoint *small = adw_breakpoint_new(adw_breakpoint_condition_parse("max-width: 720sp"));
    adw_breakpoint_add_setters(small, G_OBJECT(split), "collapsed", TRUE, NULL);
    adw_application_window_add_breakpoint(ADW_APPLICATION_WINDOW(shell->window), small);
}

void shell_navigation_populate(Shell *shell)
{
    AdwSidebar *sidebar = ADW_SIDEBAR(shell->sidebar);
    AdwSidebarSection *top = adw_sidebar_section_new();
    AdwSidebarItem *overview = adw_sidebar_item_new(_("Overview"));
    adw_sidebar_item_set_icon_name(overview, "view-grid-symbolic");
    adw_sidebar_section_append(top, overview);
    adw_sidebar_append(sidebar, top);
    for (GSList *m = shell->modules; m; m = m->next) {
        ShellModule *module = m->data;
        AdwSidebarSection *section = adw_sidebar_section_new();
        adw_sidebar_section_set_title(section, module->name);
        for (GSList *e = module->entries; e; e = e->next) {
            ShellModuleEntry *entry = e->data;
            if (entry->flags & MODULE_FLAG_HIDE)
                continue;
            AdwSidebarItem *item = adw_sidebar_item_new(entry->name);
            adw_sidebar_item_set_icon_name(item, entry_icon(entry));
            g_object_set_data(G_OBJECT(item), "entry", entry);
            adw_sidebar_section_append(section, item);
        }
        adw_sidebar_append(sidebar, section);
    }
    adw_sidebar_set_selected(sidebar, 0);
    g_signal_connect(sidebar, "notify::selected-item", G_CALLBACK(selected), shell);
    g_signal_connect(sidebar, "activated", G_CALLBACK(activated), shell);
    if (adw_overlay_split_view_get_show_sidebar(ADW_OVERLAY_SPLIT_VIEW(shell->split)))
        gtk_widget_grab_focus(shell->sidebar);
    shell_navigate(NULL);
}
