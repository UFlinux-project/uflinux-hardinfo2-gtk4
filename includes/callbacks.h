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
 *    You should received a copy of the GNU General Public License
 *    along with this program; if not, write to the Free Software
 *    Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301 USA
 */

#ifndef __CALLBACKS_H__
#define __CALLBACKS_H__

#include <gtk/gtk.h>

/* Handlers for the window actions registered in menu.c. */
void cb_about(void);
void cb_generate_report(void);
void cb_quit(void);
void cb_refresh(void);
void cb_open_web_page(void);
void cb_open_help_page(void);
void cb_open_updates_page(void);
void cb_report_bug(void);
void cb_sync_manager(void);
void cb_sync_on_startup(gboolean setting);

#endif	/* __CALLBACKS_H__ */
