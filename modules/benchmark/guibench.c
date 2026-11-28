/*
 *    hardinfo2 - System Information and Benchmark
 *    Copyright (C) 2024-2024 hwspeedy - hardinfo2 project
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

#include <gtk/gtk.h>
#include <cairo.h>
#include <stdio.h>
#include <string.h>
#include <gio/gio.h>

#include "iconcache.h"
#include "config.h"
#include "hardinfo.h"

#define CRUNCH_TIME 3
#define N_TESTS 5

/* The GPU benchmark owns a top level window and blocks until every test has
 * been drawn.  GTK4 has no gtk_main(), so drive a nested main loop instead. */
static GMainLoop *bench_loop = NULL;

static int darkmode;
static int count = 0;
static int testnumber = 0;
static GTimer *timer, *frametimer;
static gdouble score = 0.0f;
static GdkPixbuf *pixbufs[3];
static GRand *r;
double *frametime;
int *framecount;

static void guibench_stop(void)
{
    if (bench_loop && g_main_loop_is_running(bench_loop))
        g_main_loop_quit(bench_loop);
}

static void on_draw(GtkDrawingArea *area, cairo_t *cr,
                    int width, int height, gpointer data)
{
    const int divfactor[N_TESTS] = { 2231, 2122, 2113, 2334, 2332 };
    const int iterations[N_TESTS] = { 100, 300, 100, 300, 100 };
    int i;

    (void)width;
    (void)height;
    (void)data;

    g_timer_continue(frametimer);

    /* GTK4 snapshots are composited: unpainted pixels keep their previous
     * contents, so clear the surface explicitly. */
    if (darkmode)
        cairo_set_source_rgb(cr, 0, 0, 0);
    else
        cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);

    for (i = iterations[testnumber]; i >= 0; i--) {
        switch (testnumber) {
        case 0: /* Line Drawing */
            cairo_move_to(cr, g_rand_int_range(r, 0, 1024), g_rand_int_range(r, 0, 800));
            cairo_set_source_rgb(cr, g_rand_double_range(r, 0.2, 0.8),
                                 g_rand_double_range(r, 0.2, 0.8),
                                 g_rand_double_range(r, 0.2, 0.8));
            cairo_line_to(cr, g_rand_int_range(r, 0, 1024), g_rand_int_range(r, 0, 800));
            cairo_stroke(cr);
            break;
        case 1: /* Shape Drawing */
            cairo_rectangle(cr, g_rand_int_range(r, 0, 1024 - 200),
                            g_rand_int_range(r, 0, 800 - 200),
                            g_rand_int_range(r, 0, 400), g_rand_int_range(r, 0, 300));
            cairo_set_source_rgb(cr, g_rand_double_range(r, 0.2, 0.8),
                                 g_rand_double_range(r, 0.2, 0.8),
                                 g_rand_double_range(r, 0.2, 0.8));
            cairo_stroke(cr);
            break;
        case 2: /* Filled Shape Drawing */
            cairo_rectangle(cr, g_rand_int_range(r, 0, 1024 - 200),
                            g_rand_int_range(r, 0, 800 - 200),
                            g_rand_int_range(r, 0, 400), g_rand_int_range(r, 0, 300));
            if (darkmode) {
                cairo_set_source_rgb(cr, g_rand_double_range(r, 0.0, 0.3),
                                     g_rand_double_range(r, 0.0, 0.3),
                                     g_rand_double_range(r, 0.0, 0.3));
            } else {
                cairo_set_source_rgb(cr, g_rand_double_range(r, 0.7, 0.9),
                                     g_rand_double_range(r, 0.7, 0.9),
                                     g_rand_double_range(r, 0.7, 0.9));
            }
            cairo_fill(cr);
            break;
        case 3: /* Text Drawing */
            cairo_move_to(cr, g_rand_int_range(r, 0, 1024 - 100), g_rand_int_range(r, 0, 800));
            cairo_set_font_size(cr, 25);
            cairo_set_source_rgb(cr, g_rand_double_range(r, 0.2, 0.8),
                                 g_rand_double_range(r, 0.2, 0.8),
                                 g_rand_double_range(r, 0.2, 0.8));
            cairo_show_text(cr, "I \342\231\245 hardinfo2");
            break;
        case 4: /* Icon Blitting */
            /* GTK4 deprecated this without adding a cairo_set_source_texture(). */
            G_GNUC_BEGIN_IGNORE_DEPRECATIONS
            gdk_cairo_set_source_pixbuf(cr, pixbufs[g_rand_int_range(r, 0, 3)],
                                        g_rand_int_range(r, 0, 1024 - 64),
                                        g_rand_int_range(r, 0, 800 - 64));
            G_GNUC_END_IGNORE_DEPRECATIONS
            cairo_paint(cr);
            break;
        }
    }

    g_timer_stop(frametimer);
    count++;

    if (g_timer_elapsed(timer, NULL) < CRUNCH_TIME) {
        gtk_widget_queue_draw(GTK_WIDGET(area));
        return;
    }

    score += ((double)iterations[testnumber] * count /
              g_timer_elapsed(frametimer, NULL)) / divfactor[testnumber];
    frametime[testnumber] = g_timer_elapsed(frametimer, NULL);
    framecount[testnumber] = count;
    DEBUG("GPU Test %d => %d =>score:%f (frametime=%f)", testnumber, count, score,
          g_timer_elapsed(frametimer, NULL));
    count = 0;
    testnumber++;

    if (testnumber >= N_TESTS) {
        guibench_stop();
        return;
    }

    g_timer_start(frametimer);
    g_timer_stop(frametimer);
    g_timer_start(timer);
    gtk_widget_queue_draw(GTK_WIDGET(area));
}

static void guibench_window_destroyed(GtkWidget *widget, gpointer data)
{
    (void)widget;
    (void)data;
    guibench_stop();
}

double guibench(double *frameTime, int *frameCount)
{
    GtkWidget *window;
    GtkWidget *area;
    Shell *shell = shell_get_main_shell();

    frametime = frameTime;
    framecount = frameCount;
    score = 0.0;
    count = 0;
    testnumber = 0;

    DEBUG("GUIBENCH");
    pixbufs[0] = icon_cache_get_pixbuf_at_size("hardinfo2.svg", 64, 64);
    pixbufs[1] = icon_cache_get_pixbuf_at_size("sync.svg", 64, 64);
    pixbufs[2] = icon_cache_get_pixbuf_at_size("report.svg", 64, 64);

    r = g_rand_new();

    darkmode = (params.max_bench_results == 1 ? 1 : 0); /* set by hardinfo2 */

    window = gtk_window_new();
    gtk_window_set_default_size(GTK_WINDOW(window), 1024, 800);
    gtk_window_set_title(GTK_WINDOW(window), _("GPU Benchmarking..."));
    gtk_window_set_modal(GTK_WINDOW(window), TRUE);
    if (shell)
        gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(shell->window));
    g_signal_connect(window, "destroy", G_CALLBACK(guibench_window_destroyed), NULL);

    area = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(area), 1024);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(area), 800);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area), on_draw, NULL, NULL);
    gtk_window_set_child(GTK_WINDOW(window), area);

    frametimer = g_timer_new();
    g_timer_stop(frametimer);
    timer = g_timer_new();

    bench_loop = g_main_loop_new(g_main_context_default(), FALSE);
    gtk_window_present(GTK_WINDOW(window));
    g_main_loop_run(bench_loop);
    g_main_loop_unref(bench_loop);
    bench_loop = NULL;

    /* "close-request" may already have taken the window down; GTK4 windows
     * are reference-counted, so this is safe either way. */
    gtk_window_destroy(GTK_WINDOW(window));

    g_timer_destroy(timer);
    g_timer_destroy(frametimer);
    g_rand_free(r);
    g_object_unref(pixbufs[0]);
    g_object_unref(pixbufs[1]);
    g_object_unref(pixbufs[2]);

    return score;
}
