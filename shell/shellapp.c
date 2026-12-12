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

#include "hardinfo.h"
#include "shellapp.h"
#include "syncmanager.h"
#ifdef HARDINFO2_HAVE_GTK_X11
#include <gdk/x11/gdkx.h>
#endif

static GtkApplication *app;
static GThreadPool *worker;
static guint pending;

static void activate(GtkApplication *application, gpointer data)
{
    Shell *shell = shell_get_main_shell();
    if (shell && !shell->closing)
        gtk_window_present(GTK_WINDOW(shell->window));
}

gboolean hardinfo_app_init(int *argc, char ***argv)
{
    if (app)
        return TRUE;
    /* UFlinux explicitly selects Cairo on software-only desktops. Avoid
     * loading graphics drivers just to probe unused rendering backends. */
    if (!g_strcmp0(g_getenv("GSK_RENDERER"), "cairo"))
        g_setenv("GDK_DISABLE", "gl,vulkan", FALSE);
    if (!gtk_init_check())
        return FALSE;

    app = GTK_APPLICATION(adw_application_new(HI_APP_ID, G_APPLICATION_NON_UNIQUE));
    if (!g_application_register(G_APPLICATION(app), NULL, NULL)) {
        g_clear_object(&app);
        return FALSE;
    }
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
#ifdef HARDINFO2_HAVE_GTK_X11
    GdkDisplay *display = gdk_display_get_default();
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    if (GDK_IS_X11_DISPLAY(display))
        params.window_manager = g_strdup(gdk_x11_screen_get_window_manager_name(
                                          gdk_x11_display_get_screen(display)));
    G_GNUC_END_IGNORE_DEPRECATIONS
#endif
    return TRUE;
}

GtkApplication *hardinfo_app_get(void)
{
    return app;
}

int hardinfo_app_run(int argc, char **argv)
{
    /* The CLI parser already consumed the arguments. */
    int result = g_application_run(G_APPLICATION(app), 0, NULL);
    if (worker)
        g_thread_pool_free(worker, FALSE, TRUE);
    return result;
}

void shell_quit(void)
{
    Shell *shell = shell_get_main_shell();
    if (!shell->closing) {
        shell->closing = TRUE;
        g_cancellable_cancel(shell->page_cancel);
        g_cancellable_cancel(shell->detail_cancel);
        sync_manager_cancel();
        if (shell->benchmark)
            shell_benchmark_stop(shell);
        gtk_widget_set_visible(shell->window, FALSE);
    }
    /* Module callbacks may still be using data owned by a shared object. */
    if (!pending && !shell->benchmark)
        g_application_quit(G_APPLICATION(app));
}

typedef struct {
    GCancellable *cancel;
    ShellJobFunc work, done;
    gpointer data;
    GDestroyNotify destroy;
} Job;

static gboolean deliver(gpointer data)
{
    Job *job = data;
    Shell *shell = shell_get_main_shell();
    if (!shell->closing && !g_cancellable_is_cancelled(job->cancel))
        job->done(job->data);
    if (job->destroy)
        job->destroy(job->data);
    g_clear_object(&job->cancel);
    g_free(job);
    pending--;
    if (shell->closing)
        shell_quit();
    return G_SOURCE_REMOVE;
}

static void dispatch(gpointer data, gpointer unused)
{
    Job *job = data;
    if (!g_cancellable_is_cancelled(job->cancel))
        job->work(job->data);
    g_idle_add_full(G_PRIORITY_DEFAULT, deliver, job, NULL);
}

void shell_queue(GCancellable *cancel, ShellJobFunc work, ShellJobFunc done,
                 gpointer data, GDestroyNotify destroy)
{
    /* Scans, field lookups and reports all use the same module caches. */
    if (!worker)
        worker = g_thread_pool_new(dispatch, NULL, 1, TRUE, NULL);
    Job *job = g_new0(Job, 1);
    *job = (Job){ cancel ? g_object_ref(cancel) : NULL, work, done, data, destroy };
    pending++;
    g_thread_pool_push(worker, job, NULL);
}
