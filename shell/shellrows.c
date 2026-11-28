/*
 *    HardInfo2 - Displays System Information
 *    Copyright (C) 2024- Hardinfo2 Project
 *
 *    This program is free software; you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License v2.0 or later.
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
 * HiTreeItem: one row of the GTK4 sidebar.
 *
 * The GTK3 sidebar was a GtkTreeStore whose columns pointed back at the
 * ShellModule / ShellModuleEntry that produced each row.  GtkListView shows a
 * GListModel instead, so one item is created per module and per visible entry.
 * Items are built once at startup and live for the whole session, which also
 * means the sidebar never has to be rebuilt.
 */

#include <config.h>

#include <hardinfo.h>
#include <shell.h>
#include <iconcache.h>
#include <shellrows.h>

struct _HiTreeItem {
    GObject parent_instance;

    ShellModule *module;
    ShellModuleEntry *entry;
    GListStore *children;

    gchar *markup;
    GdkPaintable *icon;
    gboolean selected;
};

G_DEFINE_TYPE(HiTreeItem, hi_tree_item, G_TYPE_OBJECT)

enum {
    PROP_0,
    PROP_SELECTED,
    N_PROPS
};

static GParamSpec *props[N_PROPS] = { NULL };

static void hi_tree_item_finalize(GObject *object)
{
    HiTreeItem *self = HI_TREE_ITEM(object);

    g_clear_object(&self->children);
    g_clear_object(&self->icon);
    g_free(self->markup);

    G_OBJECT_CLASS(hi_tree_item_parent_class)->finalize(object);
}

static void hi_tree_item_get_property(GObject *object, guint id,
                                      GValue *value, GParamSpec *pspec)
{
    HiTreeItem *self = HI_TREE_ITEM(object);

    switch (id) {
    case PROP_SELECTED:
        g_value_set_boolean(value, self->selected);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, id, pspec);
    }
}

static void hi_tree_item_set_property(GObject *object, guint id,
                                      const GValue *value, GParamSpec *pspec)
{
    HiTreeItem *self = HI_TREE_ITEM(object);

    switch (id) {
    case PROP_SELECTED:
        hi_tree_item_set_selected(self, g_value_get_boolean(value));
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, id, pspec);
    }
}

static void hi_tree_item_class_init(HiTreeItemClass *klass)
{
    GObjectClass *goc = G_OBJECT_CLASS(klass);

    goc->finalize = hi_tree_item_finalize;
    goc->get_property = hi_tree_item_get_property;
    goc->set_property = hi_tree_item_set_property;

    /* The report dialog binds a GtkCheckButton to this; it has nothing to do
     * with GtkSelectionModel. */
    props[PROP_SELECTED] =
        g_param_spec_boolean("selected", NULL, NULL, FALSE,
                             G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY);
    g_object_class_install_properties(goc, N_PROPS, props);
}

static void hi_tree_item_init(HiTreeItem *self)
{
}

static HiTreeItem *hi_tree_item_new(void)
{
    return g_object_new(hi_tree_item_get_type(), NULL);
}

HiTreeItem *hi_tree_item_new_module(ShellModule *module)
{
    HiTreeItem *self = hi_tree_item_new();

    self->module = module;
    self->markup = g_markup_escape_text(module->name, -1);
    self->children = g_list_store_new(hi_tree_item_get_type());
    self->icon = icon_cache_paintable_for_pixbuf(module->icon);

    return self;
}

HiTreeItem *hi_tree_item_new_entry(ShellModule *module, ShellModuleEntry *entry)
{
    HiTreeItem *self = hi_tree_item_new();

    self->module = module;
    self->entry = entry;
    self->markup = g_markup_escape_text(entry->name, -1);
    self->icon = icon_cache_paintable_for_pixbuf(entry->icon);

    return self;
}

GListStore *hi_tree_item_get_children(HiTreeItem *self)
{
    g_return_val_if_fail(HI_IS_TREE_ITEM(self), NULL);

    return self->children;
}

ShellModule *hi_tree_item_get_module(HiTreeItem *self)
{
    g_return_val_if_fail(HI_IS_TREE_ITEM(self), NULL);

    return self->module;
}

ShellModuleEntry *hi_tree_item_get_entry(HiTreeItem *self)
{
    g_return_val_if_fail(HI_IS_TREE_ITEM(self), NULL);

    return self->entry;
}

const gchar *hi_tree_item_get_markup(HiTreeItem *self)
{
    g_return_val_if_fail(HI_IS_TREE_ITEM(self), NULL);

    return self->markup;
}

void hi_tree_item_set_markup(HiTreeItem *self, const gchar *markup)
{
    g_return_if_fail(HI_IS_TREE_ITEM(self));

    if (g_strcmp0(self->markup, markup) == 0)
        return;

    g_free(self->markup);
    self->markup = g_strdup(markup);
}

GdkPaintable *hi_tree_item_get_icon(HiTreeItem *self)
{
    g_return_val_if_fail(HI_IS_TREE_ITEM(self), NULL);

    return self->icon;
}

void hi_tree_item_set_icon(HiTreeItem *self, GdkPixbuf *pixbuf)
{
    GdkPaintable *paintable;

    g_return_if_fail(HI_IS_TREE_ITEM(self));

    paintable = icon_cache_paintable_for_pixbuf(pixbuf);
    g_set_object(&self->icon, paintable);
    g_clear_object(&paintable);
}

gboolean hi_tree_item_get_selected(HiTreeItem *self)
{
    g_return_val_if_fail(HI_IS_TREE_ITEM(self), FALSE);

    return self->selected;
}

void hi_tree_item_set_selected(HiTreeItem *self, gboolean selected)
{
    g_return_if_fail(HI_IS_TREE_ITEM(self));

    if (self->selected == selected)
        return;

    self->selected = selected;
    g_object_notify_by_pspec(G_OBJECT(self), props[PROP_SELECTED]);
}

GListModel *hi_tree_item_child_model(gpointer item, gpointer user_data)
{
    (void)user_data;

    GListStore *children =
        hi_tree_item_get_children(HI_TREE_ITEM(item));

    if (children == NULL ||
        g_list_model_get_n_items(G_LIST_MODEL(children)) == 0)
        return NULL;

    return G_LIST_MODEL(g_object_ref(children));
}

void hi_tree_items_populate(GListStore *items, GSList *modules)
{
    GSList *p;

    for (p = modules; p; p = g_slist_next(p)) {
        ShellModule *module = (ShellModule *) p->data;
        HiTreeItem *parent;
        GSList *e;

        if (!module || !module->name)
            continue;

        parent = hi_tree_item_new_module(module);

        for (e = module->entries; e; e = g_slist_next(e)) {
            ShellModuleEntry *entry = (ShellModuleEntry *) e->data;

            if (!entry->name || (entry->flags & MODULE_FLAG_HIDE))
                continue;

            g_list_store_append(parent->children,
                                hi_tree_item_new_entry(module, entry));
        }

        g_list_store_append(items, parent);
    }
}
