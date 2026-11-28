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
 * GTK4 application lifecycle helpers.
 *
 * GTK4 removed gtk_main()/gtk_main_quit()/gtk_main_iteration() and
 * gtk_dialog_run().  Everything that used to pump the global GTK main loop
 * now goes through the GMainLoop owned by our GtkApplication, and modal
 * dialogs are driven by a short-lived nested GMainLoop.
 */
#ifndef __SHELLAPP_H__
#define __SHELLAPP_H__

#include <gtk/gtk.h>

/* Create (once) and register the GtkApplication.  Returns FALSE when no
 * display can be opened, which lets the caller fall back to report mode. */
gboolean hardinfo_app_init(int *argc, char ***argv);

/* The application object, or NULL in non-GUI mode. */
GtkApplication *hardinfo_app_get(void);

/* Run the main loop.  Only valid after hardinfo_app_init() succeeded. */
int hardinfo_app_run(int argc, char **argv);

/* Quit the main loop (replaces gtk_main_quit). */
void shell_quit(void);

/* Run pending main loop iterations without blocking (replaces the
 * while (gtk_events_pending()) gtk_main_iteration_do(FALSE) idiom).
 * `max_iterations` bounds the work so a busy widget tree cannot spin. */
void shell_process_events(int max_iterations);

/* Keep the UI responsive for `msec` (replaces nonblock_sleep). */
void shell_nonblock_sleep(guint msec);

/* Run a dialog modally and return its response id (replaces
 * gtk_dialog_run).  The dialog is destroyed by this call. */
int shell_run_dialog(GtkWidget *dialog);

/* Same as shell_run_dialog(), but leaves the dialog alive so the caller can
 * keep updating it after the user pressed "OK" (sync manager, benchmark). */
int shell_dialog_run(GtkWidget *dialog);

/* GtkDialog replacement.  GTK4 deprecates GtkDialog, so the dialogs that need
 * response ids are plain modal GtkWindows with a header bar; buttons added
 * through shell_dialog_add_action_widget() carry a GtkDialog-style response id
 * and dismiss the dialog with it.  shell_dialog_new() returns the window,
 * already transient for `parent` and modal; shell_dialog_get_content_area()
 * gives the vertical box the caller fills. */
GtkWidget *shell_dialog_new(GtkWindow *parent, const char *title);
GtkWidget *shell_dialog_get_content_area(GtkWidget *dialog);
GtkWidget *shell_dialog_add_action_widget(GtkWidget *dialog, GtkWidget *button,
                                          int response);
void shell_dialog_set_default_response(GtkWidget *dialog, int response);

/* Dismiss a dialog started with shell_dialog_run() with `response`, from
 * anywhere (replaces gtk_dialog_response()). */
void shell_dialog_response(GtkWidget *dialog, int response);

/* Show a GtkFileDialog save dialog modally and return the chosen file, or NULL
 * when the user cancelled.  Takes a reference on `dialog`. */
GFile *shell_file_dialog_run_save(GtkFileDialog *dialog, GtkWindow *parent);

/* Show a modal message dialog and wait for it to be dismissed. */
void shell_message_dialog(GtkWindow *parent,
                          GtkMessageType type,
                          const char *primary_markup,
                          ...) __attribute__((format(gnu_printf, 3, 4)));

/* Show a GtkAlertDialog modally and return the index of the button the user
 * pressed (or `cancel-button` if it was dismissed). Replaces the
 * GtkMessageDialog + gtk_dialog_run() idiom. */
int shell_alert_dialog_run(GtkAlertDialog *dialog, GtkWindow *parent);

#endif /* __SHELLAPP_H__ */
