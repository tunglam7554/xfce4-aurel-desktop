/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "capture-feedback.h"

#include <canberra.h>

#define FLASH_PEAK_OPACITY 0.8
#define FLASH_FADE_US (250 * 1000)
/* Without a compositor the window cannot fade, so only blink briefly. */
#define FLASH_BLINK_US (80 * 1000)

static gboolean
flash_draw (GtkWidget *widget, cairo_t *cr, gpointer user_data)
{
  (void) widget;
  (void) user_data;
  cairo_set_source_rgb (cr, 1.0, 1.0, 1.0);
  cairo_paint (cr);
  return TRUE;
}

static gboolean
flash_tick (GtkWidget *window, GdkFrameClock *clock, gpointer user_data)
{
  gint64 *start = user_data;
  gint64 now = gdk_frame_clock_get_frame_time (clock);
  gboolean composited = gdk_screen_is_composited (gtk_widget_get_screen (window));
  gint64 duration = composited ? FLASH_FADE_US : FLASH_BLINK_US;
  gdouble progress;

  /* Time from the first painted frame: opening the editor may stall the
   * main loop right after the flash window is shown. */
  if (*start == 0)
    *start = now;

  progress = (gdouble) (now - *start) / duration;
  if (progress >= 1.0) {
    gtk_widget_destroy (window);
    return G_SOURCE_REMOVE;
  }

  if (composited)
    gtk_widget_set_opacity (window, FLASH_PEAK_OPACITY * (1.0 - progress));
  return G_SOURCE_CONTINUE;
}

static void
flash_screen (GdkDisplay *display)
{
  GdkRectangle area = { 0, 0, 0, 0 };
  GtkWidget *window;
  cairo_region_t *no_input;
  gint i;

  for (i = 0; i < gdk_display_get_n_monitors (display); i++) {
    GdkRectangle geometry;

    gdk_monitor_get_geometry (gdk_display_get_monitor (display, i), &geometry);
    if (i == 0)
      area = geometry;
    else
      gdk_rectangle_union (&area, &geometry, &area);
  }
  if (area.width <= 0 || area.height <= 0)
    return;

  /* An override-redirect popup covers panels and takes no focus. */
  window = gtk_window_new (GTK_WINDOW_POPUP);
  gtk_window_set_screen (GTK_WINDOW (window),
                         gdk_display_get_default_screen (display));
  gtk_widget_set_app_paintable (window, TRUE);
  gtk_window_move (GTK_WINDOW (window), area.x, area.y);
  gtk_window_resize (GTK_WINDOW (window), area.width, area.height);
  gtk_widget_set_opacity (window, FLASH_PEAK_OPACITY);
  g_signal_connect (window, "draw", G_CALLBACK (flash_draw), NULL);

  /* Let clicks pass through while the flash is visible. */
  gtk_widget_realize (window);
  no_input = cairo_region_create ();
  gtk_widget_input_shape_combine_region (window, no_input);
  cairo_region_destroy (no_input);

  gtk_widget_add_tick_callback (window, flash_tick,
                                g_new0 (gint64, 1), g_free);
  gtk_widget_show (window);
}

static void
play_shutter_sound (void)
{
  static ca_context *context;
  int status;

  if (context == NULL) {
    status = ca_context_create (&context);
    if (status != CA_SUCCESS) {
      g_warning ("Could not initialise sound: %s", ca_strerror (status));
      context = NULL;
      return;
    }
    ca_context_change_props (context,
                             CA_PROP_APPLICATION_NAME, "Aurel Screenshot",
                             CA_PROP_APPLICATION_ID, "org.aurel.Screenshot",
                             NULL);
  }

  status = ca_context_play (context, 0,
                            CA_PROP_EVENT_ID, "screen-capture",
                            CA_PROP_EVENT_DESCRIPTION, "Screenshot captured",
                            NULL);
  if (status != CA_SUCCESS)
    g_warning ("Could not play shutter sound: %s", ca_strerror (status));
}

void
aurel_capture_feedback_play (GdkDisplay *display)
{
  g_return_if_fail (GDK_IS_DISPLAY (display));

  play_shutter_sound ();
  flash_screen (display);
}
