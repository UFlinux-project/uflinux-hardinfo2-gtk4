// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <gtk/gtk.h>

GtkWidget *live_graph_new(void);
void live_graph_clear(GtkWidget *graph);
void live_graph_push(GtkWidget *graph, const char *value);
