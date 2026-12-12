/*
 *    HardInfo - Displays System Information
 *    Copyright (C) 2003-2007 L. A. F. Pereira <l@tia.mat.br>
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
#ifndef __SHELL_H__
#define __SHELL_H__

#include <adwaita.h>

#define HI_APP_ID "org.uflinux.SystemInformation"
#define HI_APP_NAME _("UFlinux System Information")
#define HI_PROJECT "https://github.com/UFlinux-project/uflinux-hardinfo2-gtk4"

#include "livegraph.h"

typedef struct _Shell			Shell;
typedef struct _ShellInfoTree		ShellInfoTree;
typedef struct _DetailView		DetailView;

typedef struct _ShellModule		ShellModule;
typedef struct _ShellModuleMethod	ShellModuleMethod;
typedef struct _ShellModuleEntry	ShellModuleEntry;



typedef enum {
    SHELL_ORDER_DESCENDING,
    SHELL_ORDER_ASCENDING,
} ShellOrderType;

typedef enum {
    SHELL_PACK_RESIZE = 1 << 0,
    SHELL_PACK_SHRINK = 1 << 1
} ShellPackOptions;

typedef enum {
    SHELL_VIEW_NORMAL,
    SHELL_VIEW_DUAL,
    SHELL_VIEW_LOAD_GRAPH,
    SHELL_VIEW_PROGRESS,
    SHELL_VIEW_PROGRESS_DUAL,
    SHELL_VIEW_DETAIL,
    SHELL_VIEW_N_VIEWS
} ShellViewType;

/* The five columns of the information list, in the order GtkColumnView shows
 * them.  Sorting, visibility and titles are addressed through these ids. */
typedef enum {
    INFO_COL_NAME,
    INFO_COL_VALUE,
    INFO_COL_DATA,
    INFO_COL_PROGRESS,
    INFO_COL_EXTRA1,
    INFO_COL_EXTRA2,
    INFO_N_COLS
} ShellInfoColumns;

struct _Shell {
    GtkWidget *window, *split, *sidebar, *filter, *title;
    GtkWidget *pages, *vpaned, *secondary, *note, *toasts, *run;
    GtkWidget *loadgraph, *search_bar, *search_entry;
    GSList *modules;
    ShellInfoTree *info_tree;
    ShellModuleEntry *selected;
    DetailView *detail_view;
    ShellViewType view_type;
    gboolean normalize_percentage;
    ShellOrderType _order_type;
    GCancellable *page_cancel, *detail_cancel;
    gboolean loading, closing;
    GSubprocess *benchmark;
};

struct _DetailView {
    GtkWidget		*scroll;
    GtkWidget		*view;
    GPtrArray *values;
};

/*
 * The information list: a GtkColumnView over a GListStore of HiInfoRow, with a
 * GtkSortListModel in between so a column header click reorders the rows.  A
 * sorter keeps each group together, and a group's heading is an ordinary
 * HiInfoRow at the top of its block rather than a GtkColumnView section header.
 * Rows are addressed by position in that model.
 */
struct _ShellInfoTree {
    GtkWidget		*scroll;
    GtkWidget		*view;
    GListStore		*rows;
    GtkSortListModel	*sort;
    GtkSingleSelection	*selection;

    /* Bitmasks over ShellInfoColumns, set by the modules' $ShellParam$ keys. */
    guint natural_sort_columns;
    guint nosort_columns;
    gint default_sort_column;  /* -1: default behavior */
    /* date_sort_columns - works with text value view colunm with format:
     * "Www Mmm dd hh:mm:ss yyyy" or "Www Mmm d hh:mm:ss yyyy" */
    guint date_sort_columns;
    GtkSortType default_sort_order;
    /* Counter behind the group sorter: every group of a reload gets its own
     * index, so groups stay in the order the module emitted them. */
    gint next_group_index;

    GtkColumnViewColumn *col_progress, *col_value, *col_extra1, *col_extra2, *col_textvalue;
};

struct _ShellModule {
    gchar		*name;
    GdkPixbuf		*icon;
    GModule		*dll;

    gconstpointer 	(*aboutfunc)(void);
    gchar		*(*summaryfunc) ();
    void		(*deinit) ();

    guchar		 weight;

    GSList		*entries;
};

struct _ShellModuleMethod {
    gchar	*name;
    gpointer	function;
};

struct _ShellModuleEntry {
    gchar		*name;
    GdkPixbuf		*icon;
    const char *benchmark_name;
    gboolean (*store_result)(gint index, const char *output);
    gchar		*icon_file;
    gboolean		 selected;
    gint		 number;
    guint32		 flags;

    gchar		*(*func) ();
    void		(*scan_func) (gboolean flag);

    gchar		*(*fieldfunc) (gchar * entry);
    gchar 		*(*morefunc)  (gchar * entry);
    gchar		*(*notefunc)  (gint entry);
};

void shell_init(void);
GSList *shell_shutdown(void);
Shell *shell_get_main_shell(void);
void shell_action_set_enabled(const gchar *name, gboolean active);
void shell_action_set_active(const gchar *name, gboolean active);
void shell_copy_selection_to_clipboard(void);
void shell_do_reload(gboolean reload);
void shell_navigate(ShellModuleEntry *entry);
void shell_navigation_init(Shell *shell);
void shell_navigation_populate(Shell *shell);
void shell_toast(const char *text);
void shell_benchmark_stop(Shell *shell);
void shell_benchmark_run(GtkButton *button, gpointer data);
void on_search_clicked(GtkWidget *widget, gpointer data);
void shell_status_update(const gchar *message);
void shell_view_set_enabled(gboolean setting);

/* decode special information in keys
 *
 * key syntax:
 *  [$[<flags>][<tag>]$]<name>[#[<dis>]]
 * flags:
 *  [[!][*][^]]
 *  ! = show details (moreinfo) in reports
 *  * = highlight/select this row
 *  ^ = value is/has a vendor string
 *  @ = label is escaped with key_label_escape()
 */
gboolean    key_is_flagged(const gchar *key);       /* has $[<flags>][<tag>]$ at the start of the key */
gboolean    key_is_highlighted(const gchar *key);   /* flag '*' = select/highlight */
gboolean    key_wants_details(const gchar *key);    /* flag '!' = report should include the "moreinfo" */
gboolean key_value_has_vendor_string(const gchar *key); /* flag '^' = try and match the value to a vendor */
#define key_label_escape(LBL) (gg_strescape(LBL, NULL, "=$#"))
gboolean    key_label_is_escaped(const gchar *key); /* flag '@' = the label part is key_label_escape()-d and
                                                     * needs to be g_strcompress()-ed before use.
                                                     * key_get_components() will do this automatically for label. */
gchar       *key_mi_tag(const gchar *key);          /* moreinfo lookup tag */
const gchar *key_get_name(const gchar *key);        /* get the key's name, flagged or not */
/*
 * example for key = "$*!Foo$Bar#7":
 * flags = "$*!^Foo$"  // key_is/wants_*() still works on flags
 * tag = "Foo"        // the moreinfo/icon tag
 * name = "Bar#7"     // the full unique name
 * label = "Bar"      // the label displayed
 * dis = "7"
 */
void key_get_components(const gchar *key, gchar **flags, gchar **tag, gchar **name, gchar **label, gchar **dis);

#endif				/* __SHELL_H__ */


