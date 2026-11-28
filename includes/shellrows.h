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

/*
 * Row objects backing the GTK4 sidebar GtkListView.
 *
 * The GTK3 sidebar was a GtkTreeStore whose columns pointed back at the
 * ShellModule / ShellModuleEntry that produced each row.  GtkListView shows a
 * GListModel instead, so one HiTreeItem is created per module and per visible
 * entry.  The items are built once at startup and live for the whole session,
 * which also means the sidebar never has to be rebuilt.
 */

#ifndef __SHELLROWS_H__
#define __SHELLROWS_H__

#include <gtk/gtk.h>

#include "shell.h"

G_BEGIN_DECLS

#define HI_TYPE_TREE_ITEM (hi_tree_item_get_type())
G_DECLARE_FINAL_TYPE(HiTreeItem, hi_tree_item, HI, TREE_ITEM, GObject)

/* A top level row.  Its children (created lazily by GtkTreeListModel) are the
 * module's entries, reachable through hi_tree_item_get_children(). */
HiTreeItem	*hi_tree_item_new_module(ShellModule *module);

/* A leaf row.  It keeps a reference to the owning module so that a selection
 * can be resolved back to ShellModule without walking the model. */
HiTreeItem	*hi_tree_item_new_entry(ShellModule *module,
				      ShellModuleEntry *entry);

/* The childless GListStore of a module row, or NULL for an entry row. */
GListStore	*hi_tree_item_get_children(HiTreeItem *self);

/* The module an item belongs to; entry rows return their own module. */
ShellModule	*hi_tree_item_get_module(HiTreeItem *self);

/* The entry a leaf row stands for, or NULL for a module row. */
ShellModuleEntry *hi_tree_item_get_entry(HiTreeItem *self);

const gchar	*hi_tree_item_get_markup(HiTreeItem *self);
void		 hi_tree_item_set_markup(HiTreeItem *self, const gchar *markup);

/* The row's icon, or NULL for the generic fallback.  Rows hold a GdkPaintable
 * built once from the module/entry pixbuf, which GTK4 widgets draw directly. */
GdkPaintable	*hi_tree_item_get_icon(HiTreeItem *self);
void		 hi_tree_item_set_icon(HiTreeItem *self, GdkPixbuf *pixbuf);

/* "selected" is a property so the report dialog can bind a GtkCheckButton to
 * it; it has nothing to do with GtkSelectionModel. */
gboolean	 hi_tree_item_get_selected(HiTreeItem *self);
void		 hi_tree_item_set_selected(HiTreeItem *self, gboolean selected);

/* Fills a sidebar store: one module row per module, each holding the entries
 * that are not MODULE_FLAG_HIDE. */
void		 hi_tree_items_populate(GListStore *items, GSList *modules);

/* GtkTreeListModelCreateModelFunc which turns a HiTreeItem into its children;
 * pass it to gtk_tree_list_model_new(). */
GListModel	*hi_tree_item_child_model(gpointer item, gpointer user_data);


/*
 * HiInfoRow: one row of the information list (the pane below the sidebar).
 *
 * GtkColumnView shows a flat GListModel, so the tree the GTK3 code built is
 * flattened here.  A group is a heading row (hi_info_row_new_group()) followed
 * by its field rows; every row carries the group index of the group it belongs
 * to, and a sorter keeps a group's rows together and its heading first.  The
 * headings are ordinary rows rather than GtkColumnView sections: a section
 * header tile is not rebuilt together with the rows around it, which leaves the
 * column's cell widgets pointing at freed tiles when a module is switched.
 */
#define HI_TYPE_INFO_ROW (hi_info_row_get_type())
G_DECLARE_FINAL_TYPE(HiInfoRow, hi_info_row, HI, INFO_ROW, GObject)

/* Field row.  name/value are Pango markup, as they were for the GTK3
 * cell renderers; data is the plain text used by search and the clipboard.
 * group_index keeps the row inside its group; pass 0 when there is only one. */
HiInfoRow	*hi_info_row_new(const gchar *name, const gchar *value,
			       const gchar *data, GdkPaintable *icon,
			       gint group_index);

/* The heading row of a group.  label is shown as-is (the view makes it bold);
 * it takes part in neither search, nor the clipboard, nor field updates. */
HiInfoRow	*hi_info_row_new_group(const gchar *label, gint group_index);

/* TRUE for a heading row, FALSE for a field row. */
gboolean	 hi_info_row_is_group(HiInfoRow *self);

const gchar	*hi_info_row_get_name(HiInfoRow *self);
const gchar	*hi_info_row_get_value(HiInfoRow *self);
void		 hi_info_row_set_value(HiInfoRow *self, const gchar *value);
const gchar	*hi_info_row_get_data(HiInfoRow *self);
void		 hi_info_row_set_data(HiInfoRow *self, const gchar *data);
GdkPaintable	*hi_info_row_get_icon(HiInfoRow *self);
void		 hi_info_row_set_icon(HiInfoRow *self, GdkPaintable *icon);
/* Progress in 0..1, or -1 when the row has no progress bar. */
double		 hi_info_row_get_progress(HiInfoRow *self);
void		 hi_info_row_set_progress(HiInfoRow *self, double progress);
gint		 hi_info_row_get_group(HiInfoRow *self);
/* Two optional extra columns, also Pango markup. */
const gchar	*hi_info_row_get_extra1(HiInfoRow *self);
void		 hi_info_row_set_extra1(HiInfoRow *self, const gchar *extra1);
const gchar	*hi_info_row_get_extra2(HiInfoRow *self);
void		 hi_info_row_set_extra2(HiInfoRow *self, const gchar *extra2);
/* The field key ("cpu-freq" and friends), used to find a row again when an
 * update arrives. */
const gchar	*hi_info_row_get_key(HiInfoRow *self);
void		 hi_info_row_set_key(HiInfoRow *self, const gchar *key);

GType		 hi_info_row_get_type(void) G_GNUC_CONST;

G_END_DECLS

#endif				/* __SHELLROWS_H__ */
