/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "region-selector.h"

struct _AurelRegionSelector {
  GtkWidget *window;
  GdkRectangle area;          /* all monitors, root coordinates */
  GdkRectangle region;        /* selection, root coordinates */
  cairo_surface_t *snapshot;  /* only used without a compositor */
  gboolean dragging;
  gint start_x, start_y;
  void (*selected) (gpointer user_data);
  gpointer user_data;
};

static gboolean
layer_draw (GtkWidget *widget, cairo_t *cr, gpointer user_data)
{
  AurelRegionSelector *self = user_data;
  gdouble x = self->region.x - self->area.x;
  gdouble y = self->region.y - self->area.y;
  gboolean has_region = self->region.width > 0 && self->region.height > 0;

  (void) widget;
  cairo_set_operator (cr, CAIRO_OPERATOR_SOURCE);
  if (self->snapshot != NULL)
    cairo_set_source_surface (cr, self->snapshot, 0, 0);
  else
    cairo_set_source_rgba (cr, 0, 0, 0, 0);
  cairo_paint (cr);
  cairo_set_operator (cr, CAIRO_OPERATOR_OVER);

  /* Dim everything except the selection. */
  cairo_rectangle (cr, 0, 0, self->area.width, self->area.height);
  if (has_region)
    cairo_rectangle (cr, x, y, self->region.width, self->region.height);
  cairo_set_fill_rule (cr, CAIRO_FILL_RULE_EVEN_ODD);
  cairo_set_source_rgba (cr, 0, 0, 0, 0.4);
  cairo_fill (cr);

  if (has_region) {
    gchar text[48];

    cairo_set_source_rgb (cr, 1, 1, 1);
    cairo_set_line_width (cr, 1);
    cairo_rectangle (cr, x - 0.5, y - 0.5,
                     self->region.width + 1, self->region.height + 1);
    cairo_stroke (cr);
    g_snprintf (text, sizeof text, "%d × %d",
                self->region.width, self->region.height);
    cairo_set_font_size (cr, 14);
    cairo_move_to (cr, x, y > 22 ? y - 8 : y + self->region.height + 18);
    cairo_show_text (cr, text);
  }
  return TRUE;
}

static void
drag_to (AurelRegionSelector *self, gdouble x_root, gdouble y_root)
{
  gint x = CLAMP ((gint) x_root, self->area.x, self->area.x + self->area.width);
  gint y = CLAMP ((gint) y_root, self->area.y, self->area.y + self->area.height);

  self->region.x = MIN (x, self->start_x);
  self->region.y = MIN (y, self->start_y);
  self->region.width = ABS (x - self->start_x);
  self->region.height = ABS (y - self->start_y);
  gtk_widget_queue_draw (self->window);
}

static gboolean
layer_pressed (GtkWidget *widget, GdkEventButton *event, gpointer user_data)
{
  AurelRegionSelector *self = user_data;

  (void) widget;
  if (event->button != GDK_BUTTON_PRIMARY)
    return TRUE;
  self->dragging = TRUE;
  self->start_x = (gint) event->x_root;
  self->start_y = (gint) event->y_root;
  drag_to (self, event->x_root, event->y_root);
  return TRUE;
}

static gboolean
layer_motion (GtkWidget *widget, GdkEventMotion *event, gpointer user_data)
{
  AurelRegionSelector *self = user_data;

  (void) widget;
  if (self->dragging)
    drag_to (self, event->x_root, event->y_root);
  return TRUE;
}

static gboolean
layer_released (GtkWidget *widget, GdkEventButton *event, gpointer user_data)
{
  AurelRegionSelector *self = user_data;

  (void) widget;
  if (!self->dragging || event->button != GDK_BUTTON_PRIMARY)
    return TRUE;
  drag_to (self, event->x_root, event->y_root);
  self->dragging = FALSE;
  /* A plain click clears the selection. */
  if (self->region.width < 3 || self->region.height < 3) {
    self->region.width = self->region.height = 0;
    gtk_widget_queue_draw (self->window);
  } else if (self->selected != NULL) {
    self->selected (self->user_data);
  }
  return TRUE;
}

AurelRegionSelector *
aurel_region_selector_new (GCallback selected, gpointer user_data)
{
  AurelRegionSelector *self = g_new0 (AurelRegionSelector, 1);

  self->selected = (void (*) (gpointer)) selected;
  self->user_data = user_data;
  return self;
}

void
aurel_region_selector_show (AurelRegionSelector *self, GtkWidget *toolbar)
{
  GdkDisplay *display = gtk_widget_get_display (toolbar);
  GdkScreen *screen = gtk_widget_get_screen (toolbar);
  GdkCursor *cursor;
  GdkVisual *visual;
  gint i;

  if (self->window != NULL)
    return;

  for (i = 0; i < gdk_display_get_n_monitors (display); i++) {
    GdkRectangle geometry;

    gdk_monitor_get_geometry (gdk_display_get_monitor (display, i), &geometry);
    if (i == 0)
      self->area = geometry;
    else
      gdk_rectangle_union (&self->area, &geometry, &self->area);
  }

  self->window = gtk_window_new (GTK_WINDOW_POPUP);
  gtk_window_set_screen (GTK_WINDOW (self->window), screen);
  visual = gdk_screen_get_rgba_visual (screen);
  if (visual != NULL && gdk_screen_is_composited (screen)) {
    gtk_widget_set_visual (self->window, visual);
  } else {
    /* No transparency: draw over a still image of the screen instead. */
    GdkWindow *root = gdk_screen_get_root_window (screen);
    gint scale = gdk_window_get_scale_factor (root);
    GdkPixbuf *pixbuf = gdk_pixbuf_get_from_window (
        root, self->area.x, self->area.y, self->area.width, self->area.height);

    if (pixbuf != NULL) {
      self->snapshot = gdk_cairo_surface_create_from_pixbuf (pixbuf, scale, NULL);
      g_object_unref (pixbuf);
    }
  }
  gtk_widget_set_app_paintable (self->window, TRUE);
  gtk_window_move (GTK_WINDOW (self->window), self->area.x, self->area.y);
  gtk_window_resize (GTK_WINDOW (self->window),
                     self->area.width, self->area.height);
  gtk_widget_add_events (self->window, GDK_BUTTON_PRESS_MASK |
                         GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
  g_signal_connect (self->window, "draw", G_CALLBACK (layer_draw), self);
  g_signal_connect (self->window, "button-press-event",
                    G_CALLBACK (layer_pressed), self);
  g_signal_connect (self->window, "motion-notify-event",
                    G_CALLBACK (layer_motion), self);
  g_signal_connect (self->window, "button-release-event",
                    G_CALLBACK (layer_released), self);

  gtk_widget_realize (self->window);
  cursor = gdk_cursor_new_from_name (display, "crosshair");
  gdk_window_set_cursor (gtk_widget_get_window (self->window), cursor);
  g_clear_object (&cursor);

  gtk_widget_show (self->window);
  /* Both are popups, so the one raised last is on top. */
  gdk_window_raise (gtk_widget_get_window (toolbar));
}

void
aurel_region_selector_hide (AurelRegionSelector *self)
{
  if (self == NULL || self->window == NULL)
    return;

  gtk_widget_destroy (self->window);
  self->window = NULL;
  self->dragging = FALSE;
  g_clear_pointer (&self->snapshot, cairo_surface_destroy);
  gdk_display_sync (gdk_display_get_default ());
}

gboolean
aurel_region_selector_get_region (AurelRegionSelector *self,
                                  GdkRectangle *region)
{
  if (self == NULL || self->region.width < 3 || self->region.height < 3)
    return FALSE;
  *region = self->region;
  return TRUE;
}

void
aurel_region_selector_free (AurelRegionSelector *self)
{
  aurel_region_selector_hide (self);
  g_free (self);
}
