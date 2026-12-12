// SPDX-License-Identifier: GPL-2.0-or-later
#include "hardinfo.h"
#include "shellapp.h"
#include <signal.h>

typedef struct {
    ShellModuleEntry *entry;
    AdwDialog *dialog;
    GtkWidget *stop;
    char *output;
    gboolean stopped, valid;
} Run;

static void store_result(gpointer data)
{
    Run *run = data;
    run->valid = run->entry->store_result(run->entry->number, run->output);
}

static void run_done(gpointer data)
{
    Run *run = data;
    Shell *shell = shell_get_main_shell();
    g_signal_handlers_disconnect_by_data(run->dialog, run);
    g_signal_handlers_disconnect_by_data(run->stop, run);
    adw_dialog_force_close(run->dialog);
    gtk_widget_set_sensitive(shell->run, TRUE);
    if (run->stopped)
        shell_toast(_("Benchmark stopped"));
    else if (!run->valid)
        shell_toast(_("Benchmark failed. Check that the required tools are installed."));
    else if (shell->selected == run->entry)
        shell_do_reload(FALSE);
}

static void run_free(gpointer data)
{
    Run *run = data;
    g_clear_object(&run->dialog);
    g_free(run->output);
    g_free(run);
}

static void finished(GObject *source, GAsyncResult *result, gpointer data)
{
    Shell *shell = shell_get_main_shell();
    Run *run = data;
    gboolean success = g_subprocess_communicate_utf8_finish(G_SUBPROCESS(source), result,
                                                            &run->output, NULL, NULL)
                       && g_subprocess_get_successful(G_SUBPROCESS(source));
    g_clear_object(&shell->benchmark);
    if (shell->closing) {
        run_free(run);
        shell_quit();
    } else if (success && !run->stopped) {
        shell_queue(NULL, store_result, run_done, run, run_free);
    } else {
        run_done(run);
        run_free(run);
    }
}

static void stop_run(Run *run)
{
    Shell *shell = shell_get_main_shell();
    if (shell->benchmark && !run->stopped) {
        run->stopped = TRUE;
        shell_benchmark_stop(shell);
    }
}

static void child_group(gpointer data)
{
    setpgid(0, 0);
}

void shell_benchmark_stop(Shell *shell)
{
    /* The benchmark may itself be waiting for sysbench or iperf. */
    const char *pid = g_subprocess_get_identifier(shell->benchmark);
    if (pid) {
        pid_t group = (pid_t)g_ascii_strtoll(pid, NULL, 10);
        if (group > 1)
            kill(-group, SIGKILL);
        g_subprocess_force_exit(shell->benchmark);
    }
}

void shell_benchmark_run(GtkButton *button, gpointer data)
{
    Shell *shell = data;
    ShellModuleEntry *entry = shell->selected;
    if (!entry || !entry->store_result || shell->benchmark || params.skip_benchmarks)
        return;
    g_autoptr(GError) error = NULL;
    g_autoptr(GSubprocessLauncher) launcher = g_subprocess_launcher_new(
        G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
    g_subprocess_launcher_set_child_setup(launcher, child_group, NULL, NULL);
    gboolean dark = adw_style_manager_get_dark(adw_style_manager_get_default());
    shell->benchmark = g_subprocess_launcher_spawn(launcher, &error, params.argv0,
                              "-b", entry->benchmark_name, "-n", dark ? "1" : "0", NULL);
    if (!shell->benchmark) {
        shell_toast(error->message);
        return;
    }
    gtk_widget_set_sensitive(shell->run, FALSE);
    Run *run = g_new0(Run, 1);
    run->entry = entry;
    run->dialog = g_object_ref_sink(adw_dialog_new());
    adw_dialog_set_title(run->dialog, entry->name);
    adw_dialog_set_can_close(run->dialog, FALSE);
    adw_dialog_set_content_width(run->dialog, 380);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_margin_bottom(box, 24);
    gtk_box_append(GTK_BOX(box), adw_header_bar_new());
    GtkWidget *spinner = adw_spinner_new();
    gtk_widget_set_size_request(spinner, 36, 36);
    gtk_box_append(GTK_BOX(box), spinner);
    gtk_box_append(GTK_BOX(box), gtk_label_new(_("Running benchmark…")));
    GtkWidget *stop = gtk_button_new_with_mnemonic(_("_Stop"));
    gtk_widget_add_css_class(stop, "destructive-action");
    gtk_widget_add_css_class(stop, "pill");
    gtk_widget_set_halign(stop, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(box), stop);
    run->stop = stop;
    g_signal_connect_swapped(stop, "clicked", G_CALLBACK(stop_run), run);
    g_signal_connect_swapped(run->dialog, "close-attempt", G_CALLBACK(stop_run), run);
    adw_dialog_set_child(run->dialog, box);
    adw_dialog_present(run->dialog, shell->window);
    g_subprocess_communicate_utf8_async(shell->benchmark, NULL, NULL, finished, run);
}
