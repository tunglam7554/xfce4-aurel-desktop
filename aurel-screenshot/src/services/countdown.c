/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "countdown.h"

#include <gtk/gtk.h>

#define COUNTDOWN_SIZE 180
/* Time for the screen to repaint after the number is removed. */
#define COUNTDOWN_SETTLE_MS 200

typedef struct {
  GMainLoop *loop;
  GtkWidget *window;
  guint remaining;
} Countdown;

static gboolean
countdown_draw (GtkWidget *widget, cairo_t *cr, gpointer user_data)
{
  Countdown *countdown = user_data;
  gint width = gtk_widget_get_allocated_width (widget);
  gint height = gtk_widget_get_allocated_height (widget);
  cairo_text_extents_t extents;
  gchar text[16];

  /* Transparent corners need a compositor; otherwise draw a dark square. */
  cairo_set_operator (cr, CAIRO_OPERATOR_SOURCE);
  if (gdk_screen_is_composited (gtk_widget_get_screen (widget))) {
    cairo_set_source_rgba (cr, 0, 0, 0, 0);
    cairo_paint (cr);
    cairo_arc (cr, width / 2.0, height / 2.0,
               MIN (width, height) / 2.0, 0, 2 * G_PI);
    cairo_set_source_rgba (cr, 0, 0, 0, 0.7);
    cairo_fill (cr);
  } else {
    cairo_set_source_rgb (cr, 0.12, 0.12, 0.12);
    cairo_paint (cr);
  }

  cairo_set_operator (cr, CAIRO_OPERATOR_OVER);
  cairo_set_source_rgb (cr, 1, 1, 1);
  cairo_select_font_face (cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                          CAIRO_FONT_WEIGHT_BOLD);
  cairo_set_font_size (cr, 96);
  g_snprintf (text, sizeof text, "%u", countdown->remaining);
  cairo_text_extents (cr, text, &extents);
  cairo_move_to (cr,
                 (width - extents.width) / 2.0 - extents.x_bearing,
                 (height - extents.height) / 2.0 - extents.y_bearing);
  cairo_show_text (cr, text);
  return TRUE;
}

static gboolean
countdown_settled (gpointer user_data)
{
  g_main_loop_quit (user_data);
  return G_SOURCE_REMOVE;
}

static gboolean
countdown_tick (gpointer user_data)
{
  Countdown *countdown = user_data;

  if (--countdown->remaining > 0) {
    gtk_widget_queue_draw (countdown->window);
    return G_SOURCE_CONTINUE;
  }

  gtk_widget_destroy (countdown->window);
  gdk_display_sync (gdk_display_get_default ());
  g_timeout_add (COUNTDOWN_SETTLE_MS, countdown_settled, countdown->loop);
  return G_SOURCE_REMOVE;
}

/* A popup takes no focus, so the active window stays the same, and the empty
 * input shape lets the user keep working underneath it. */
static GtkWidget *
countdown_window_new (Countdown *countdown)
{
  GdkDisplay *display = gdk_display_get_default ();
  GtkWidget *window = gtk_window_new (GTK_WINDOW_POPUP);
  GdkVisual *visual;
  GdkMonitor *monitor;
  GdkRectangle area;
  cairo_region_t *no_input;
  gint x, y;

  visual = gdk_screen_get_rgba_visual (gtk_widget_get_screen (window));
  if (visual != NULL)
    gtk_widget_set_visual (window, visual);
  gtk_widget_set_app_paintable (window, TRUE);

  gdk_device_get_position (
      gdk_seat_get_pointer (gdk_display_get_default_seat (display)),
      NULL, &x, &y);
  monitor = gdk_display_get_monitor_at_point (display, x, y);
  gdk_monitor_get_geometry (monitor, &area);
  gtk_window_resize (GTK_WINDOW (window), COUNTDOWN_SIZE, COUNTDOWN_SIZE);
  gtk_window_move (GTK_WINDOW (window),
                   area.x + (area.width - COUNTDOWN_SIZE) / 2,
                   area.y + (area.height - COUNTDOWN_SIZE) / 2);
  g_signal_connect (window, "draw", G_CALLBACK (countdown_draw), countdown);

  gtk_widget_realize (window);
  no_input = cairo_region_create ();
  gtk_widget_input_shape_combine_region (window, no_input);
  cairo_region_destroy (no_input);
  return window;
}

void
aurel_countdown_run (guint seconds)
{
  Countdown countdown = { 0 };

  if (seconds == 0)
    return;

  countdown.remaining = seconds;
  countdown.loop = g_main_loop_new (NULL, FALSE);
  countdown.window = countdown_window_new (&countdown);
  gtk_widget_show (countdown.window);
  g_timeout_add (1000, countdown_tick, &countdown);
  g_main_loop_run (countdown.loop);
  g_main_loop_unref (countdown.loop);
}
