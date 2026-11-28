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
#ifndef __MENU_H__
#define __MENU_H__

#include <shell.h>

/* Window action names (registered on the GtkApplicationWindow, so the
 * detailed name used by menus and buttons is "win.<name>"). */
#define HI_ACT_REPORT       "report"
#define HI_ACT_SYNC         "sync"
#define HI_ACT_SYNC_STARTUP "sync-on-startup"
#define HI_ACT_QUIT         "quit"
#define HI_ACT_REFRESH      "refresh"
#define HI_ACT_SIDE_PANE    "side-pane"
#define HI_ACT_SEARCH       "search"
#define HI_ACT_COPY         "copy"
#define HI_ACT_UPDATE       "update"
#define HI_ACT_ABOUT        "about"
#define HI_ACT_WEBSITE      "web-site"
#define HI_ACT_HELP         "help"
#define HI_ACT_UPDATES      "updates"
#define HI_ACT_REPORT_BUG   "report-bug"

/* Registers the window action group and search bar, and returns the header
 * bar to install with gtk_window_set_titlebar(). */
GtkWidget *menu_init(Shell *shell);

#endif	/* __MENU_H__ */
