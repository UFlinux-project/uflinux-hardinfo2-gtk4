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
#include <iconcache.h>
#include <config.h>
#include <hardinfo.h>

static GHashTable *cache = NULL;
static GHashTable *tex_cache = NULL;

void icon_cache_init(void)
{
    if (!cache) {
        DEBUG("initializing icon cache");
	cache = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref);
	tex_cache = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
					 g_object_unref);
    }
}

/* GTK4 deprecated gdk_texture_new_for_pixbuf() without offering a replacement,
 * so build the texture from the pixbuf's own pixels. GdkPixbuf always stores
 * bytes in R,G,B,A order, which is exactly GDK_MEMORY_R8G8B8A8. */
GdkPaintable *icon_cache_paintable_for_pixbuf(const GdkPixbuf *pixbuf)
{
    GdkPixbuf *rgba;
    GdkPaintable *texture;
    gconstpointer pixels;
    guint length = 0;

    if (!pixbuf)
	return NULL;

    if (gdk_pixbuf_get_has_alpha(pixbuf)
	&& gdk_pixbuf_get_n_channels(pixbuf) == 4) {
	rgba = g_object_ref((GdkPixbuf *)pixbuf);
    } else {
	rgba = gdk_pixbuf_add_alpha(pixbuf, FALSE, 0, 0, 0);
	if (!rgba)
	    return NULL;
    }

    pixels = gdk_pixbuf_get_pixels_with_length(rgba, &length);

    g_autoptr(GBytes) bytes = g_bytes_new(pixels, length);
    texture = GDK_PAINTABLE(gdk_memory_texture_new(
	gdk_pixbuf_get_width(rgba), gdk_pixbuf_get_height(rgba),
	GDK_MEMORY_R8G8B8A8, bytes,
	gdk_pixbuf_get_rowstride(rgba)));

    g_object_unref(rgba);

    return texture;
}

/* Textures are cached because converting a pixbuf costs a copy of its pixels;
 * the cache also lets every caller share one GPU upload. */
static GdkPaintable *cached_paintable(const gchar *key, GdkPixbuf *pixbuf)
{
    GdkPaintable *texture;

    if (!pixbuf)
	return NULL;

    if (!tex_cache) icon_cache_init();

    texture = g_hash_table_lookup(tex_cache, key);
    if (!texture) {
	texture = icon_cache_paintable_for_pixbuf(pixbuf);
	if (texture)
	    g_hash_table_insert(tex_cache, g_strdup(key), texture);
    }

    return texture ? g_object_ref(texture) : NULL;
}

GdkPixbuf *icon_cache_get_pixbuf(const gchar * file)
{
    GdkPixbuf *icon;
    gchar *ikey;
   
    if (!cache) icon_cache_init();
   
    ikey = g_strdup_printf("%s" ICON_SUFFIX(DEF_ICON_SIZE), file);
    icon = g_hash_table_lookup(cache, ikey);
   
    if (!icon)
    {
        gchar *path;
      
        path = g_build_filename(params.path_data, "pixmaps", file, NULL);
        icon = gdk_pixbuf_new_from_file_at_size(path, DEF_ICON_SIZE, DEF_ICON_SIZE, NULL);
        if (icon) g_hash_table_insert(cache, g_strdup(ikey), icon);
      
        g_free(path);
    }
   
    g_free(ikey);
   
    if (icon) g_object_ref(icon);
   
    return icon;
}

/* gtk_image_new_from_paintable() keeps its own reference, so the reference
 * handed out by cached_paintable() is dropped again right away. */
static GtkWidget *image_from_cached_pixbuf(const gchar *ikey, GdkPixbuf *pixbuf)
{
    GdkPaintable *texture = cached_paintable(ikey, pixbuf);
    GtkWidget *image = gtk_image_new_from_paintable(texture);

    g_clear_object(&texture);

    return image;
}

GtkWidget *icon_cache_get_image(const gchar * file)
{
    GdkPixbuf *icon;
    GtkWidget *image;
    gchar *ikey;

    icon = icon_cache_get_pixbuf(file);
    ikey = g_strdup_printf("%s" ICON_SUFFIX(DEF_ICON_SIZE), file);
    image = image_from_cached_pixbuf(ikey, icon);
    g_free(ikey);
    g_clear_object(&icon);

    return image;
}

GdkPixbuf *icon_cache_get_pixbuf_at_size(const gchar * file, gint wid, gint hei)
{
    GdkPixbuf *icon;
    gchar *ikey;
   
    if (!cache) icon_cache_init();
   
    ikey = g_strdup_printf("%s@%ix%i", file, wid, hei);
    icon = g_hash_table_lookup(cache, ikey);
   
    if (!icon)
    {
        gchar *path;
      
        path = g_build_filename(params.path_data, "pixmaps", file, NULL);
        icon = gdk_pixbuf_new_from_file_at_size(path, wid, hei, NULL);
        if (icon) g_hash_table_insert(cache, g_strdup(ikey), icon);
      
        g_free(path);
    }
   
    g_free(ikey);
   
    if (icon) g_object_ref(icon);

    return icon;
}

GtkWidget *icon_cache_get_image_at_size(const gchar * file, gint wid,
					gint hei)
{
    GdkPixbuf *icon;
    GtkWidget *image;
    gchar *ikey;

    icon = icon_cache_get_pixbuf_at_size(file, wid, hei);
    ikey = g_strdup_printf("%s@%ix%i", file, wid, hei);
    image = image_from_cached_pixbuf(ikey, icon);
    g_free(ikey);
    g_clear_object(&icon);

    return image;
}

GdkPaintable *icon_cache_get_paintable(const gchar * file)
{
    GdkPixbuf *icon;
    GdkPaintable *texture;
    gchar *ikey;

    icon = icon_cache_get_pixbuf(file);
    ikey = g_strdup_printf("%s" ICON_SUFFIX(DEF_ICON_SIZE), file);
    texture = cached_paintable(ikey, icon);
    g_free(ikey);
    g_clear_object(&icon);

    return texture;
}

GdkPaintable *icon_cache_get_paintable_at_size(const gchar * file, gint wid,
					       gint hei)
{
    GdkPixbuf *icon;
    GdkPaintable *texture;
    gchar *ikey;

    icon = icon_cache_get_pixbuf_at_size(file, wid, hei);
    ikey = g_strdup_printf("%s@%ix%i", file, wid, hei);
    texture = cached_paintable(ikey, icon);
    g_free(ikey);
    g_clear_object(&icon);

    return texture;
}
