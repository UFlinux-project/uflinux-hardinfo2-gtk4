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

typedef struct {
    GMainLoop *loop;
    gulong response_id;
    gulong close_id;
    int response;
} ModalRun;

static void modal_response_cb(GtkDialog *dialog, int response, gpointer data)
{
    ModalRun *mr = data;

    (void)dialog;
    mr->response = response;
    g_main_loop_quit(mr->loop);
}

static gboolean modal_close_cb(GtkWindow *window, gpointer data)
{
    ModalRun *mr = data;

    (void)window;
    mr->response = GTK_RESPONSE_DELETE_EVENT;
    g_main_loop_quit(mr->loop);

    return FALSE;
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
    GtkDialog *dialog;
    ModalRun mr;

    g_return_val_if_fail(GTK_IS_DIALOG(widget), GTK_RESPONSE_NONE);

    dialog = GTK_DIALOG(widget);
    mr.loop = g_main_loop_new(g_main_context_default(), FALSE);
    mr.response = GTK_RESPONSE_NONE;

    mr.response_id = g_signal_connect(dialog, "response", G_CALLBACK(modal_response_cb), &mr);
    mr.close_id = g_signal_connect(dialog, "close-request", G_CALLBACK(modal_close_cb), &mr);

    gtk_window_present(GTK_WINDOW(dialog));
    g_main_loop_run(mr.loop);

    if (mr.response_id)
        g_signal_handler_disconnect(dialog, mr.response_id);
    if (mr.close_id)
        g_signal_handler_disconnect(dialog, mr.close_id);
    g_main_loop_unref(mr.loop);

    return mr.response;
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

    va_start(args, primary_markup);
    markup = g_markup_vprintf_escaped(primary_markup ? primary_markup : "", args);
    va_end(args);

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
