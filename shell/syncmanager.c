/*
 *    HardInfo2 - System Information and Benchmark
 *    Copyright (C) 2003-2009 L. A. F. Pereira <l@tia.mat.br>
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

#include "hardinfo.h"
#include "menu.h"
#include "syncmanager.h"
#include <json-glib/json-glib.h>
#include <libsoup/soup.h>
#include <glib/gstdio.h>

static GSList *entries;
static GCancellable *active;

void sync_manager_add_entry(SyncEntry *entry)
{
    entries = g_slist_prepend(entries, entry);
}

void sync_manager_clear_entries(void)
{
    g_clear_pointer(&entries, g_slist_free);
}

void sync_manager_cancel(void)
{
    g_cancellable_cancel(active);
}

typedef struct {
    GtkWidget *dialog, *progress, *button;
    GPtrArray *choices;
} DownloadDialog;

/* Query parameters are deliberately limited to software/data versions and
 * the number of comparisons. Never derive them from a machine scan. */
static char *download_uri(const char *file)
{
    const char *server = "https://api.hardinfo2.org";
    if (g_str_equal(file, "benchmark.json"))
        return g_strdup_printf("%s/%s?ver=%s&L=%d&rel=%d", server, file,
                               VERSION, params.max_bench_results, RELEASE);
    return g_strdup_printf("%s/%s", server, file);
}

static gboolean download(SoupSession *session, const char *name, GCancellable *cancel, GError **error)
{
    g_autofree char *uri = download_uri(name);
    g_autoptr(GFile) dest = NULL;
    g_autoptr(SoupMessage) message = soup_message_new("GET", uri);
    g_autoptr(GInputStream) stream = soup_session_send(session, message, cancel, error);
    if (!stream)
        return FALSE;
#if SOUP_CHECK_VERSION(3,0,0)
    int status = soup_message_get_status(message);
#else
    int status = message->status_code;
#endif
    if (status != 200) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s (HTTP %d)", name, status);
        return FALSE;
    }
    g_autoptr(GByteArray) bytes = g_byte_array_new();
    guint8 buf[16384];
    gssize n;
    while ((n = g_input_stream_read(stream, buf, sizeof buf, cancel, error)) > 0) {
        if (bytes->len + n > 16 * 1024 * 1024)
            break;
        g_byte_array_append(bytes, buf, n);
    }
    if (n < 0)
        return FALSE;
    if (n || !bytes->len || bytes->data[0] == '<')
        goto invalid;
    if (g_str_has_suffix(name, ".json")) {
        g_autoptr(JsonParser) parser = json_parser_new();
        if (!json_parser_load_from_data(parser, (char *)bytes->data, bytes->len, error))
            return FALSE;
        if (!g_strcmp0(name, "benchmark.json")) {
            JsonNode *root = json_parser_get_root(parser);
            if (!root || !JSON_NODE_HOLDS_OBJECT(root) ||
                !json_object_has_member(json_node_get_object(root), "CPU Fibonacci") ||
                !JSON_NODE_HOLDS_ARRAY(json_object_get_member(json_node_get_object(root), "CPU Fibonacci")))
                goto invalid;
        }
    }
    dest = g_file_new_build_filename(g_get_user_config_dir(), "hardinfo2", name, NULL);
    return g_file_replace_contents(dest, (char *)bytes->data, bytes->len, NULL, FALSE,
                                   G_FILE_CREATE_PRIVATE, NULL, cancel, error);
invalid:
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, _("Invalid download for %s"), name);
    return FALSE;
}

/* Network waits must never occupy the module queue. Only one transfer is
 * active at once, and the task owns copies of all filenames. */
static void download_worker(GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
    GPtrArray *files = data;
    g_autoptr(SoupSession) session = g_object_new(SOUP_TYPE_SESSION, "timeout", 10, NULL);
    gboolean startup = !g_async_result_get_user_data(G_ASYNC_RESULT(task));
    gboolean changed = FALSE;
    for (guint i = 0; i < files->len; i++) {
        const char *name = g_ptr_array_index(files, i);
        if (startup) {
            g_autofree char *path = g_build_filename(g_get_user_config_dir(), "hardinfo2", name, NULL);
            GStatBuf st;
            if (g_stat(path, &st) == 0 && st.st_mtime > g_get_real_time() / G_USEC_PER_SEC - 86400)
                continue;
        }
        GError *error = NULL;
        changed = TRUE;
        if (!download(session, name, cancel, &error)) {
            g_task_return_error(task, error);
            return;
        }
    }
    g_task_return_boolean(task, changed);
}

static void downloaded(GObject *source, GAsyncResult *result, gpointer data)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(AdwDialog) dialog = data;
    g_clear_object(&active);
    gboolean ok = g_task_propagate_boolean(G_TASK(result), &error);
    if (shell_get_main_shell()->closing)
        return;
    if (dialog)
        adw_dialog_force_close(dialog);
    shell_action_set_enabled(HI_ACT_SYNC, TRUE);
    if (ok) {
        shell_toast(_("Data downloaded"));
        if (!shell_get_main_shell()->loading)
            shell_do_reload(FALSE);
    } else if (error && !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        shell_toast(error->message);
    }
}

static void start_download(GtkButton *button, DownloadDialog *ui)
{
    if (active) {
        sync_manager_cancel();
        return;
    }
    GPtrArray *files = g_ptr_array_new_with_free_func(g_free);
    gboolean comparisons = FALSE;
    guint i = 0;
    for (GSList *l = entries; l; l = l->next, i++) {
        SyncEntry *entry = l->data;
        if (ui && !adw_switch_row_get_active(g_ptr_array_index(ui->choices, i)))
            continue;
        if (g_str_equal(entry->file_name, "benchmark.json"))
            comparisons = TRUE;
        else
            g_ptr_array_add(files, g_strdup(entry->file_name));
    }
    if (comparisons)
        g_ptr_array_add(files, g_strdup("benchmark.json"));
    if (!files->len) {
        g_ptr_array_unref(files);
        return;
    }
    if (ui) {
        for (i = 0; i < ui->choices->len; i++)
            gtk_widget_set_sensitive(g_ptr_array_index(ui->choices, i), FALSE);
        gtk_widget_set_visible(ui->progress, TRUE);
        gtk_button_set_label(button, _("Cancel"));
        adw_dialog_set_can_close(ADW_DIALOG(ui->dialog), FALSE);
    }
    shell_action_set_enabled(HI_ACT_SYNC, FALSE);
    active = g_cancellable_new();
    g_autoptr(GTask) task = g_task_new(NULL, active, downloaded, ui ? g_object_ref(ui->dialog) : NULL);
    g_task_set_task_data(task, files, (GDestroyNotify)g_ptr_array_unref);
    g_task_run_in_thread(task, download_worker);
}

void sync_manager_update_on_startup(void)
{
    start_download(NULL, NULL);
}

void sync_manager_show(GtkWidget *parent)
{
    DownloadDialog *ui = g_new0(DownloadDialog, 1);
    ui->dialog = GTK_WIDGET(adw_dialog_new());
    ui->choices = g_ptr_array_new();
    g_object_set_data_full(G_OBJECT(ui->dialog), "download", ui, g_free);
    g_object_set_data_full(G_OBJECT(ui->dialog), "choices", ui->choices, (GDestroyNotify)g_ptr_array_unref);
    AdwDialog *dialog = ADW_DIALOG(ui->dialog);
    adw_dialog_set_title(dialog, _("Download Data"));
    adw_dialog_set_content_width(dialog, 480);
    adw_dialog_set_content_height(dialog, 540);
    AdwToolbarView *view = ADW_TOOLBAR_VIEW(adw_toolbar_view_new());
    AdwHeaderBar *bar = ADW_HEADER_BAR(adw_header_bar_new());
    ui->progress = adw_spinner_new();
    gtk_widget_set_visible(ui->progress, FALSE);
    adw_header_bar_pack_start(bar, ui->progress);
    ui->button = gtk_button_new_with_label(_("Download"));
    gtk_widget_add_css_class(ui->button, "suggested-action");
    g_signal_connect(ui->button, "clicked", G_CALLBACK(start_download), ui);
    g_signal_connect_swapped(dialog, "close-attempt", G_CALLBACK(sync_manager_cancel), NULL);
    adw_header_bar_pack_end(bar, ui->button);
    adw_toolbar_view_add_top_bar(view, GTK_WIDGET(bar));
    AdwPreferencesPage *page = ADW_PREFERENCES_PAGE(adw_preferences_page_new());
    AdwPreferencesGroup *group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_description(group, _("Download databases from HardInfo2. Hardware details and benchmark results stay on this computer."));
    for (GSList *l = entries; l; l = l->next) {
        SyncEntry *entry = l->data;
        GtkWidget *row = adw_switch_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), _(entry->name));
        adw_switch_row_set_active(ADW_SWITCH_ROW(row), TRUE);
        g_ptr_array_add(ui->choices, row);
        adw_preferences_group_add(group, row);
    }
    adw_preferences_page_add(page, group);
    adw_toolbar_view_set_content(view, GTK_WIDGET(page));
    adw_dialog_set_child(dialog, GTK_WIDGET(view));
    adw_dialog_present(dialog, parent);
}
