// SPDX-License-Identifier: GPL-2.0-or-later
// Based on the HardInfo2 live graph by hwspeedy.
#include <adwaita.h>
#include <math.h>
#include "livegraph.h"

#define CAPACITY 1800
typedef struct {
    double time, value;
} Sample;

typedef struct {
    Sample samples[CAPACITY];
    guint count, next;
    char unit[24];
} History;

static void draw(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    History *history = data;
    if (history->count < 2 || width < 160 || height < 68)
        return;

    guint first = (history->next + CAPACITY - history->count) % CAPACITY;
    double start = history->samples[first].time;
    double end = history->samples[(history->next + CAPACITY - 1) % CAPACITY].time;
    double low = history->samples[first].value, high = low;
    for (guint i = 0; i < history->count; i++) {
        double v = history->samples[(first + i) % CAPACITY].value;
        low = MIN(low, v);
        high = MAX(high, v);
    }
    if (high == low) {
        low -= 1;
        high += 1;
    }
    const char *unit = history->unit;
    double divisor = 1;
    if (g_str_equal(unit, "KiB") && high >= 1024) {
        divisor = high >= 1048576 ? 1048576 : 1024;
        unit = divisor == 1024 ? "MiB" : "GiB";
    }
    GdkRGBA fg;
    gtk_widget_get_color(GTK_WIDGET(area), &fg);
    g_autoptr(PangoLayout) layout = gtk_widget_create_pango_layout(GTK_WIDGET(area), NULL);
    double left = MIN(110, width / 3), w = width - left - 12, h = height - 46;
    int steps = CLAMP(height / 42, 1, 4);
    for (int i = 0; i <= steps; i++) {
        double y = 12 + h * i / steps;
        char label[64];
        g_snprintf(label, sizeof label, "%.5g %s", (high - (high - low) * i / steps) / divisor, unit);
        pango_layout_set_text(layout, label, -1);
        pango_layout_set_width(layout, (left - 12) * PANGO_SCALE);
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
        pango_layout_set_alignment(layout, PANGO_ALIGN_RIGHT);
        gdk_cairo_set_source_rgba(cr, &fg);
        cairo_move_to(cr, 4, y - 9);
        pango_cairo_show_layout(cr, layout);
        cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue, 0.18);
        cairo_rectangle(cr, left, floor(y), w, 1);
        cairo_fill(cr);
    }
    gdk_cairo_set_source_rgba(cr, &fg);
    pango_layout_set_width(layout, -1);
    char age[32];
    g_snprintf(age, sizeof age, "−%.0f s", end - start);
    pango_layout_set_text(layout, age, -1);
    cairo_move_to(cr, left, height - 26);
    pango_cairo_show_layout(cr, layout);
    pango_layout_set_text(layout, "0 s", -1);
    cairo_move_to(cr, width - 36, height - 26);
    pango_cairo_show_layout(cr, layout);
    AdwStyleManager *style = adw_style_manager_get_default();
    AdwAccentColor accent = adw_style_manager_get_accent_color(style);
    GdkRGBA line;
    adw_accent_color_to_standalone_rgba(accent, adw_style_manager_get_dark(style), &line);
    gdk_cairo_set_source_rgba(cr, adw_style_manager_get_high_contrast(style) ? &fg : &line);
    cairo_new_path(cr);
    cairo_set_line_width(cr, 2);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    for (guint i = 0; i < history->count; i++) {
        Sample sample = history->samples[(first + i) % CAPACITY];
        cairo_line_to(cr, left + w * (sample.time - start) / MAX(0.001, end - start),
                      12 + h * (high - sample.value) / (high - low));
    }
    cairo_stroke(cr);
}

GtkWidget *live_graph_new(void)
{
    GtkWidget *area = gtk_drawing_area_new();
    History *history = g_new0(History, 1);
    g_object_set_data(G_OBJECT(area), "history", history);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area), draw, history, g_free);
    gtk_widget_set_size_request(area, -1, 100);
    return area;
}

void live_graph_clear(GtkWidget *graph)
{
    History *history = g_object_get_data(G_OBJECT(graph), "history");
    history->count = history->next = 0;
    gtk_widget_queue_draw(graph);
}

void live_graph_push(GtkWidget *graph, const char *value)
{
    if (!gtk_widget_get_mapped(graph))
        return;
    History *history = g_object_get_data(G_OBJECT(graph), "history");
    char *end;
    double v = g_strtod(value, &end);
    if (value == end || !isfinite(v))
        return;
    while (g_ascii_isspace(*end))
        end++;
    g_strlcpy(history->unit, strlen(end) < sizeof history->unit ? end : "", sizeof history->unit);
    history->samples[history->next] = (Sample){g_get_monotonic_time() / 1e6, v};
    history->count = MIN(CAPACITY, history->count + 1);
    history->next = (history->next + 1) % CAPACITY;
    gtk_widget_queue_draw(graph);
}
