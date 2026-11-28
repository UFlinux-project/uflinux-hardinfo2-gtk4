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

/*
 * HiInfoRow: one row of the information list.
 *
 * The GTK3 information list was a GtkTreeStore: one group row per section with
 * the field rows underneath it.  GtkColumnView wants a flat GListModel, so the
 * tree is flattened here: a group becomes a heading row followed by its field
 * rows, all sharing one group_index, and the sorter in shell.c keeps each
 * group's rows together with the heading first.  Group headings are plain rows
 * on purpose -- GtkColumnView draws sections from separate tiles which are not
 * rebuilt along with the rows, so a rebuild that empties the model leaves the
 * columns holding cells whose parent is already gone.
 *
 * Values are stored as Pango markup, exactly as the GTK3 cell renderers got
 * them, so modules did not have to change.  "key" is the field name a later
 * update_() call arrives with; rows are found through a hash table built when
 * a section is loaded, so an update does not have to scan the model.
 */

struct _HiInfoRow {
    GObject parent_instance;

    gchar *name;
    gchar *value;
    gchar *data;
    gchar *key;
    gchar *extra1;
    gchar *extra2;
    GdkPaintable *icon;
    double progress;
    gint group_index;
    gboolean is_group;
};

G_DEFINE_TYPE(HiInfoRow, hi_info_row, G_TYPE_OBJECT)

enum {
    INFO_PROP_0,
    INFO_PROP_NAME,
    INFO_PROP_VALUE,
    INFO_PROP_DATA,
    INFO_PROP_ICON,
    INFO_PROP_PROGRESS,
    INFO_PROP_GROUP,
    INFO_PROP_EXTRA1,
    INFO_PROP_EXTRA2,
    INFO_PROP_KEY,
    INFO_N_PROPS
};

static GParamSpec *info_props[INFO_N_PROPS] = { NULL };

static void hi_info_row_finalize(GObject *object)
{
    HiInfoRow *self = HI_INFO_ROW(object);

    g_free(self->name);
    g_free(self->value);
    g_free(self->data);
    g_free(self->key);
    g_free(self->extra1);
    g_free(self->extra2);
    g_clear_object(&self->icon);

    G_OBJECT_CLASS(hi_info_row_parent_class)->finalize(object);
}

static void hi_info_row_get_property(GObject *object, guint id,
                                     GValue *value, GParamSpec *pspec)
{
    HiInfoRow *self = HI_INFO_ROW(object);

    switch (id) {
    case INFO_PROP_NAME:
        g_value_set_string(value, self->name);
        break;
    case INFO_PROP_VALUE:
        g_value_set_string(value, self->value);
        break;
    case INFO_PROP_DATA:
        g_value_set_string(value, self->data);
        break;
    case INFO_PROP_ICON:
        g_value_set_object(value, self->icon);
        break;
    case INFO_PROP_PROGRESS:
        g_value_set_double(value, self->progress);
        break;
    case INFO_PROP_GROUP:
        g_value_set_int(value, self->group_index);
        break;
    case INFO_PROP_EXTRA1:
        g_value_set_string(value, self->extra1);
        break;
    case INFO_PROP_EXTRA2:
        g_value_set_string(value, self->extra2);
        break;
    case INFO_PROP_KEY:
        g_value_set_string(value, self->key);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, id, pspec);
    }
}

static void hi_info_row_set_property(GObject *object, guint id,
                                     const GValue *value, GParamSpec *pspec)
{
    HiInfoRow *self = HI_INFO_ROW(object);

    switch (id) {
    case INFO_PROP_NAME:
        g_free(self->name);
        self->name = g_value_dup_string(value);
        break;
    case INFO_PROP_VALUE:
        hi_info_row_set_value(self, g_value_get_string(value));
        break;
    case INFO_PROP_DATA:
        hi_info_row_set_data(self, g_value_get_string(value));
        break;
    case INFO_PROP_ICON:
        hi_info_row_set_icon(self, g_value_get_object(value));
        break;
    case INFO_PROP_PROGRESS:
        hi_info_row_set_progress(self, g_value_get_double(value));
        break;
    case INFO_PROP_GROUP:
        self->group_index = g_value_get_int(value);
        break;
    case INFO_PROP_EXTRA1:
        hi_info_row_set_extra1(self, g_value_get_string(value));
        break;
    case INFO_PROP_EXTRA2:
        hi_info_row_set_extra2(self, g_value_get_string(value));
        break;
    case INFO_PROP_KEY:
        hi_info_row_set_key(self, g_value_get_string(value));
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, id, pspec);
    }
}

static void hi_info_row_class_init(HiInfoRowClass *klass)
{
    GObjectClass *goc = G_OBJECT_CLASS(klass);

    goc->finalize = hi_info_row_finalize;
    goc->get_property = hi_info_row_get_property;
    goc->set_property = hi_info_row_set_property;

    info_props[INFO_PROP_NAME] =
        g_param_spec_string("name", NULL, NULL, NULL, G_PARAM_READWRITE);
    info_props[INFO_PROP_VALUE] =
        g_param_spec_string("value", NULL, NULL, NULL, G_PARAM_READWRITE);
    info_props[INFO_PROP_DATA] =
        g_param_spec_string("data", NULL, NULL, NULL, G_PARAM_READWRITE);
    info_props[INFO_PROP_ICON] =
        g_param_spec_object("icon", NULL, NULL, GDK_TYPE_PAINTABLE,
                            G_PARAM_READWRITE);
    /* -1 means "this row has no progress bar"; the factory hides the widget
     * for those rows, so the range has to allow it. */
    info_props[INFO_PROP_PROGRESS] =
        g_param_spec_double("progress", NULL, NULL, -1.0, 1.0, -1.0,
                            G_PARAM_READWRITE);
    info_props[INFO_PROP_GROUP] =
        g_param_spec_int("group", NULL, NULL, G_MININT, G_MAXINT, 0,
                         G_PARAM_READWRITE);
    info_props[INFO_PROP_EXTRA1] =
        g_param_spec_string("extra1", NULL, NULL, NULL, G_PARAM_READWRITE);
    info_props[INFO_PROP_EXTRA2] =
        g_param_spec_string("extra2", NULL, NULL, NULL, G_PARAM_READWRITE);
    info_props[INFO_PROP_KEY] =
        g_param_spec_string("key", NULL, NULL, NULL, G_PARAM_READWRITE);

    g_object_class_install_properties(goc, INFO_N_PROPS, info_props);
}

static void hi_info_row_init(HiInfoRow *self)
{
    self->progress = -1.0;
}

HiInfoRow *
hi_info_row_new(const gchar *name, const gchar *value, const gchar *data,
                GdkPaintable *icon, gint group_index)
{
    HiInfoRow *row = g_object_new(HI_TYPE_INFO_ROW, NULL);

    row->name = g_strdup(name);
    row->value = g_strdup(value);
    row->data = g_strdup(data);
    row->group_index = group_index;
    if (icon)
        row->icon = g_object_ref(icon);

    return row;
}

HiInfoRow *
hi_info_row_new_group(const gchar *label, gint group_index)
{
    HiInfoRow *row = hi_info_row_new(label, NULL, NULL, NULL, group_index);

    row->is_group = TRUE;

    return row;
}

gboolean
hi_info_row_is_group(HiInfoRow *self)
{
    return self->is_group;
}

const gchar *
hi_info_row_get_name(HiInfoRow *self)
{
    return self->name;
}

const gchar *
hi_info_row_get_value(HiInfoRow *self)
{
    return self->value;
}

void
hi_info_row_set_value(HiInfoRow *self, const gchar *value)
{
    if (g_strcmp0(self->value, value) == 0)
        return;

    g_free(self->value);
    self->value = g_strdup(value);
    g_object_notify_by_pspec(G_OBJECT(self), info_props[INFO_PROP_VALUE]);
}

const gchar *
hi_info_row_get_data(HiInfoRow *self)
{
    return self->data;
}

void
hi_info_row_set_data(HiInfoRow *self, const gchar *data)
{
    if (g_strcmp0(self->data, data) == 0)
        return;

    g_free(self->data);
    self->data = g_strdup(data);
    g_object_notify_by_pspec(G_OBJECT(self), info_props[INFO_PROP_DATA]);
}

GdkPaintable *
hi_info_row_get_icon(HiInfoRow *self)
{
    return self->icon;
}

void
hi_info_row_set_icon(HiInfoRow *self, GdkPaintable *icon)
{
    if (self->icon == icon)
        return;

    g_set_object(&self->icon, icon);
    g_object_notify_by_pspec(G_OBJECT(self), info_props[INFO_PROP_ICON]);
}

double
hi_info_row_get_progress(HiInfoRow *self)
{
    return self->progress;
}

void
hi_info_row_set_progress(HiInfoRow *self, double progress)
{
    if (self->progress == progress)
        return;

    self->progress = progress;
    g_object_notify_by_pspec(G_OBJECT(self), info_props[INFO_PROP_PROGRESS]);
}

gint
hi_info_row_get_group(HiInfoRow *self)
{
    return self->group_index;
}

const gchar *
hi_info_row_get_extra1(HiInfoRow *self)
{
    return self->extra1;
}

void
hi_info_row_set_extra1(HiInfoRow *self, const gchar *extra1)
{
    if (g_strcmp0(self->extra1, extra1) == 0)
        return;

    g_free(self->extra1);
    self->extra1 = g_strdup(extra1);
    g_object_notify_by_pspec(G_OBJECT(self), info_props[INFO_PROP_EXTRA1]);
}

const gchar *
hi_info_row_get_extra2(HiInfoRow *self)
{
    return self->extra2;
}

void
hi_info_row_set_extra2(HiInfoRow *self, const gchar *extra2)
{
    if (g_strcmp0(self->extra2, extra2) == 0)
        return;

    g_free(self->extra2);
    self->extra2 = g_strdup(extra2);
    g_object_notify_by_pspec(G_OBJECT(self), info_props[INFO_PROP_EXTRA2]);
}

const gchar *
hi_info_row_get_key(HiInfoRow *self)
{
    return self->key;
}

void
hi_info_row_set_key(HiInfoRow *self, const gchar *key)
{
    g_free(self->key);
    self->key = g_strdup(key);
}
