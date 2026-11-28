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

#ifndef __ICONCACHE_H__
#define __ICONCACHE_H__

#include <gtk/gtk.h>

#define DEF_ICON_SIZE 24
#define ICON_SUFFIX(size) "@" #size "x" #size

void		 icon_cache_init(void);
GdkPixbuf	*icon_cache_get_pixbuf(const gchar *file);
GtkWidget	*icon_cache_get_image(const gchar *file);
GdkPixbuf	*icon_cache_get_pixbuf_at_size(const gchar *file, gint wid, gint hei);
GtkWidget	*icon_cache_get_image_at_size(const gchar *file, gint wid, gint hei);

/* GTK4 widgets draw GdkPaintable, not GdkPixbuf. These return a texture built
 * once per (file, size) pair and cached, so repeated updates are cheap. */
GdkPaintable	*icon_cache_get_paintable(const gchar *file);
GdkPaintable	*icon_cache_get_paintable_at_size(const gchar *file, gint wid, gint hei);

/* Converts an already loaded pixbuf (e.g. ShellModuleEntry.icon) instead of a
 * file. Not cached: the caller is expected to keep the result. */
GdkPaintable	*icon_cache_paintable_for_pixbuf(const GdkPixbuf *pixbuf);

#endif	/* __ICONCACHE_H__ */
