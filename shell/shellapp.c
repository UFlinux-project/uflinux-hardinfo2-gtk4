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

#include <config.h>
#include <stdarg.h>
#include <hardinfo.h>
#include <shellapp.h>

static GtkApplication *app = NULL;
static gboolean app_held = FALSE;

/* The window is built by shell_init() before the loop starts, but GApplication
 * still emits "activate" when it has nothing else to do; without a handler it
 * warns. */
static void app_activate(GtkApplication *application, gpointer data)
{
    (void)application;
    (void)data;
}

gboolean hardinfo_app_init(int *argc, char ***argv)
{
    GError *err = NULL;

    if (app)
        return TRUE;

    /*
     * A NULL application id keeps hardinfo2 multi-instance and avoids
     * requiring a session bus.  Registering (instead of running) is the
     * GTK4 replacement for gtk_init_check(): it opens the display and
     * reports failure without starting the main loop.
     */
    app = gtk_application_new(NULL, G_APPLICATION_DEFAULT_FLAGS);
    if (!app)
        return FALSE;

    if (!g_application_register(G_APPLICATION(app), NULL, &err)) {
        DEBUG("cannot connect to the display: %s", err && err->message ? err->message : "unknown");
        g_clear_error(&err);
        g_object_unref(app);
        app = NULL;
        return FALSE;
    }

    g_signal_connect(app, "activate", G_CALLBACK(app_activate), NULL);

    /* Keep the loop alive independently of window lifetime; shell_quit()
     * releases this, so quitting stays under our control as it was with
     * gtk_main(). */
    g_application_hold(G_APPLICATION(app));
    app_held = TRUE;

    return TRUE;
}

GtkApplication *hardinfo_app_get(void)
{
    return app;
}

int hardinfo_app_run(int argc, char **argv)
{
    (void)argc;
    (void)argv; /* hardinfo2 parses its own command line, GApplication must not */

    if (!app)
        return 1;

    return g_application_run(G_APPLICATION(app), 0, NULL);
}

void shell_quit(void)
{
    if (!app)
        return;

    if (app_held) {
        app_held = FALSE;
        g_application_release(G_APPLICATION(app));
    }

    g_application_quit(G_APPLICATION(app));
}

void shell_process_events(int max_iterations)
{
    GMainContext *ctx = g_main_context_default();

    while (max_iterations-- > 0 && g_main_context_pending(ctx))
        g_main_context_iteration(ctx, FALSE);
}

typedef struct {
    GMainLoop *loop;
    guint timer;
} SleepWake;

static gboolean sleep_wake_cb(gpointer data)
{
    SleepWake *wake = data;

    wake->timer = 0;
    g_main_loop_quit(wake->loop);

    return G_SOURCE_REMOVE;
}

void shell_nonblock_sleep(guint msec)
{
    SleepWake wake;

    wake.loop = g_main_loop_new(g_main_context_default(), FALSE);
    wake.timer = g_timeout_add(msec, sleep_wake_cb, &wake);
    g_main_loop_run(wake.loop);

    if (wake.timer)
        g_source_remove(wake.timer);
    g_main_loop_unref(wake.loop);
}

/* GtkDialog replacement.
 *
 * GTK4 deprecates GtkDialog (and gtk_dialog_run()), but the dialogs that need
 * a response id are few and simple, so they are plain modal GtkWindows with a
 * header bar here.  Buttons registered with shell_dialog_add_action_widget()
 * keep GtkDialog's "response id" model, which lets the callers keep their
 * existing switch-on-response code. */

#define DIALOG_RESPONSE_KEY "hi-dialog-response"
#define DIALOG_RUN_KEY "hi-dialog-run"
#define DIALOG_AREA_KEY "hi-dialog-area"
#define DIALOG_ACTIONS_KEY "hi-dialog-actions"
#define DIALOG_BUTTONS_KEY "hi-dialog-buttons"
#define BUTTON_RESPONSE_KEY "hi-button-response"

typedef struct {
    GMainLoop *loop;
    gulong close_id;
    int response;
} ModalRun;

static void free_button_array(gpointer data)
{
    g_ptr_array_free((GPtrArray *)data, TRUE);
}

static GtkWidget *dialog_action_button_for_response(GtkWidget *dialog, int response)
{
    GPtrArray *buttons = g_object_get_data(G_OBJECT(dialog), DIALOG_BUTTONS_KEY);
    guint i;

    for (i = 0; buttons && i < buttons->len; i++) {
        GtkWidget *b = g_ptr_array_index(buttons, i);

        if (GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), BUTTON_RESPONSE_KEY)) == response)
            return b;
    }

    return NULL;
}

static gboolean modal_close_cb(GtkWindow *window, gpointer data)
{
    ModalRun *mr = data;

    (void)window;
    mr->response = GTK_RESPONSE_DELETE_EVENT;
    g_main_loop_quit(mr->loop);

    return FALSE;
}

static void dialog_button_clicked_cb(GtkButton *button, gpointer dialog)
{
    int response = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), BUTTON_RESPONSE_KEY));

    shell_dialog_response(GTK_WIDGET(dialog), response);
}

GtkWidget *shell_dialog_new(GtkWindow *parent, const char *title)
{
    GtkWidget *win = gtk_window_new();
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *bar = gtk_header_bar_new();
    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *area = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);

    gtk_window_set_title(GTK_WINDOW(win), title);
    gtk_window_set_transient_for(GTK_WINDOW(win), parent);
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);

    gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(bar), FALSE);
    gtk_widget_set_halign(actions, GTK_ALIGN_END);
    gtk_widget_set_valign(actions, GTK_ALIGN_CENTER);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(bar), actions);

    gtk_box_append(GTK_BOX(vbox), bar);
    gtk_widget_set_margin_start(area, 12);
    gtk_widget_set_margin_end(area, 12);
    gtk_widget_set_margin_top(area, 12);
    gtk_widget_set_margin_bottom(area, 12);
    gtk_box_append(GTK_BOX(vbox), area);
    gtk_window_set_child(GTK_WINDOW(win), vbox);

    g_object_set_data(G_OBJECT(win), DIALOG_AREA_KEY, area);
    g_object_set_data(G_OBJECT(win), DIALOG_ACTIONS_KEY, actions);

    return win;
}

GtkWidget *shell_dialog_get_content_area(GtkWidget *dialog)
{
    g_return_val_if_fail(GTK_IS_WINDOW(dialog), NULL);

    return g_object_get_data(G_OBJECT(dialog), DIALOG_AREA_KEY);
}

GtkWidget *shell_dialog_add_action_widget(GtkWidget *dialog, GtkWidget *button, int response)
{
    GtkWidget *actions;
    GPtrArray *button_list;

    g_return_val_if_fail(GTK_IS_WINDOW(dialog), button);
    g_return_val_if_fail(GTK_IS_BUTTON(button), button);

    actions = g_object_get_data(G_OBJECT(dialog), DIALOG_ACTIONS_KEY);
    g_return_val_if_fail(actions != NULL, button);

    g_object_set_data(G_OBJECT(button), BUTTON_RESPONSE_KEY, GINT_TO_POINTER(response));
    g_signal_connect(button, "clicked", G_CALLBACK(dialog_button_clicked_cb), dialog);

    button_list = g_object_get_data(G_OBJECT(dialog), DIALOG_BUTTONS_KEY);
    if (!button_list) {
        button_list = g_ptr_array_new();
        g_object_set_data_full(G_OBJECT(dialog), DIALOG_BUTTONS_KEY, button_list,
                               free_button_array);
    }
    g_ptr_array_add(button_list, button);
    gtk_box_append(GTK_BOX(actions), button);

    return button;
}

void shell_dialog_set_default_response(GtkWidget *dialog, int response)
{
    GtkWidget *button;

    g_return_if_fail(GTK_IS_WINDOW(dialog));

    button = dialog_action_button_for_response(dialog, response);
    if (button)
        gtk_window_set_default_widget(GTK_WINDOW(dialog), button);
}

void shell_dialog_response(GtkWidget *dialog, int response)
{
    ModalRun *mr;

    g_return_if_fail(GTK_IS_WINDOW(dialog));

    g_object_set_data(G_OBJECT(dialog), DIALOG_RESPONSE_KEY, GINT_TO_POINTER(response));

    mr = g_object_get_data(G_OBJECT(dialog), DIALOG_RUN_KEY);
    if (mr)
        g_main_loop_quit(mr->loop);
}

int shell_run_dialog(GtkWidget *widget)
{
    int response = shell_dialog_run(widget);

    /* gtk_dialog_run() used to drop the dialog's last ref for the caller. */
    gtk_window_destroy(GTK_WINDOW(widget));

    return response;
}

int shell_dialog_run(GtkWidget *widget)
{
    ModalRun mr;

    g_return_val_if_fail(GTK_IS_WINDOW(widget), GTK_RESPONSE_NONE);

    mr.loop = g_main_loop_new(g_main_context_default(), FALSE);
    mr.response = GTK_RESPONSE_NONE;
    mr.close_id = g_signal_connect(widget, "close-request", G_CALLBACK(modal_close_cb), &mr);

    g_object_set_data(G_OBJECT(widget), DIALOG_RESPONSE_KEY, GINT_TO_POINTER(GTK_RESPONSE_NONE));
    g_object_set_data(G_OBJECT(widget), DIALOG_RUN_KEY, &mr);

    gtk_window_present(GTK_WINDOW(widget));
    g_main_loop_run(mr.loop);

    g_object_set_data(G_OBJECT(widget), DIALOG_RUN_KEY, NULL);
    g_signal_handler_disconnect(widget, mr.close_id);
    g_main_loop_unref(mr.loop);

    mr.response = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(widget), DIALOG_RESPONSE_KEY));

    return mr.response;
}

typedef struct {
    GMainLoop *loop;
    GFile *file;
} FileRun;

static void file_save_done_cb(GObject *source, GAsyncResult *res, gpointer data)
{
    FileRun *fr = data;

    fr->file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), res, NULL);
    g_main_loop_quit(fr->loop);
}

GFile *shell_file_dialog_run_save(GtkFileDialog *dialog, GtkWindow *parent)
{
    FileRun fr;

    g_return_val_if_fail(GTK_IS_FILE_DIALOG(dialog), NULL);

    fr.loop = g_main_loop_new(g_main_context_default(), FALSE);
    fr.file = NULL;

    gtk_file_dialog_save(dialog, parent, NULL, file_save_done_cb, &fr);
    g_main_loop_run(fr.loop);
    g_main_loop_unref(fr.loop);

    return fr.file;
}

typedef struct {
    GMainLoop *loop;
    int response;
} AlertRun;

static void alert_choose_cb(GObject *source, GAsyncResult *result, gpointer data)
{
    AlertRun *ar = data;
    GError *err = NULL;

    ar->response = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, &err);
    g_clear_error(&err);
    g_main_loop_quit(ar->loop);
}

int shell_alert_dialog_run(GtkAlertDialog *dialog, GtkWindow *parent)
{
    AlertRun ar;

    g_return_val_if_fail(GTK_IS_ALERT_DIALOG(dialog), GTK_RESPONSE_NONE);

    ar.loop = g_main_loop_new(g_main_context_default(), FALSE);
    ar.response = gtk_alert_dialog_get_cancel_button(dialog);

    gtk_alert_dialog_choose(dialog, parent, NULL, alert_choose_cb, &ar);
    g_main_loop_run(ar.loop);
    g_main_loop_unref(ar.loop);

    return ar.response;
}

/* GtkAlertDialog shows plain text, so turn the markup the callers pass into
 * plain text instead of showing the tags verbatim. Entities are resolved by
 * the parser; the elements themselves only carry presentation we cannot use. */
static void markup_text_cb(GMarkupParseContext *ctx, const gchar *text,
                           gsize len, gpointer data, GError **err)
{
    g_string_append_len((GString *)data, text, len);
    (void)ctx;
    (void)err;
}

static gchar *markup_to_plain(const gchar *markup)
{
    static const GMarkupParser parser = {
        NULL, NULL, markup_text_cb, NULL, NULL
    };
    GMarkupParseContext *ctx;
    GString *plain = g_string_new(NULL);

    ctx = g_markup_parse_context_new(&parser, G_MARKUP_TREAT_CDATA_AS_TEXT,
                                     plain, NULL);
    if (!g_markup_parse_context_parse(ctx, markup, -1, NULL)
        || !g_markup_parse_context_end_parse(ctx, NULL))
	g_string_assign(plain, markup);

    g_markup_parse_context_free(ctx);

    return g_string_free(plain, FALSE);
}

void shell_message_dialog(GtkWindow *parent,
                          GtkMessageType type,
                          const char *primary_markup,
                          ...)
{
    GtkAlertDialog *dialog;
    const char *buttons[] = { N_("_Close"), NULL };
    va_list args;
    gchar *markup;
    gchar *message;

    (void)type; /* GtkAlertDialog has no severity icon. */

    if (primary_markup) {
        va_start(args, primary_markup);
        markup = g_markup_vprintf_escaped(primary_markup, args);
        va_end(args);
    } else {
        markup = g_strdup("");
    }

    message = markup_to_plain(markup);

    dialog = gtk_alert_dialog_new("%s", message);
    gtk_alert_dialog_set_modal(dialog, TRUE);
    buttons[0] = _("_Close");
    gtk_alert_dialog_set_buttons(dialog, buttons);
    gtk_alert_dialog_set_cancel_button(dialog, 0);
    gtk_alert_dialog_set_default_button(dialog, 0);

    shell_alert_dialog_run(dialog, parent);

    g_object_unref(dialog);
    g_free(message);
    g_free(markup);
}
