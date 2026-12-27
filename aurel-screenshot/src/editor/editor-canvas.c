/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "editor-canvas.h"
#include "annotations/annotation.h"
#include "tools/editor-tool.h"
#include "tools/crop-tool.h"
#include "history/editor-history.h"
#include <math.h>

#define CANVAS_DATA_KEY "aurel-editor-canvas-state"
#define MIN_ZOOM 0.05
#define MAX_ZOOM 8.0
#define MAX_FIT_ZOOM 2.0

typedef struct {
  AurelEditorDocument *document;
  AurelAnnotationModel *annotations;
  AurelEditorHistory *history;
  AurelCropSelection crop;
  AurelToolInteraction interaction;
  AurelEditorTool active_tool;
  AurelAnnotationType shape;
  GdkRGBA color;
  gdouble stroke_width;
  GtkAdjustment *horizontal;
  GtkAdjustment *vertical;
  gint viewport_width;
  gint viewport_height;
  gdouble zoom;
  gdouble fit_zoom;
  gboolean fit_mode;
  gboolean panning;
  gdouble pan_start_x;
  gdouble pan_start_y;
  gdouble pan_start_h;
  gdouble pan_start_v;
  gdouble pending_h;
  gdouble pending_v;
  guint scroll_tick_id;
  GdkCursorType cursor_type;
  guint64 saved_state_id;
  AurelEditorZoomChangedFunc zoom_changed;
  gpointer zoom_changed_data;
  AurelEditorHistoryChangedFunc history_changed;
  gpointer history_changed_data;
} CanvasState;

static CanvasState *
get_canvas_state (GtkWidget *canvas)
{
  return g_object_get_data (G_OBJECT (canvas), CANVAS_DATA_KEY);
}

static gint
ceil_to_int (gdouble value)
{
  gint integer = (gint) value;
  return value > integer ? integer + 1 : integer;
}

static void
canvas_state_free (gpointer data)
{
  CanvasState *state = data;
  aurel_editor_document_unref (state->document);
  aurel_annotation_model_free (state->annotations);
  aurel_editor_history_free (state->history);
  g_clear_object (&state->horizontal);
  g_clear_object (&state->vertical);
  g_free (state);
}

static void
notify_history_changed (CanvasState *state)
{
  if (state->history_changed != NULL)
    state->history_changed (aurel_editor_history_can_undo (state->history),
                            aurel_editor_history_can_redo (state->history),
                            aurel_editor_history_get_state_id (state->history) !=
                              state->saved_state_id,
                            state->history_changed_data);
}

static void
record_history (CanvasState *state)
{
  aurel_editor_history_record (state->history, state->annotations,
                               aurel_editor_document_get_image (state->document));
  notify_history_changed (state);
}

static void
notify_zoom_changed (CanvasState *state)
{
  if (state->zoom_changed != NULL)
    state->zoom_changed (state->zoom, state->zoom_changed_data);
}

static void
update_canvas_size (GtkWidget *canvas, CanvasState *state)
{
  GdkPixbuf *image = aurel_editor_document_get_image (state->document);
  gint image_width = gdk_pixbuf_get_width (image);
  gint image_height = gdk_pixbuf_get_height (image);
  gint width = MAX (state->viewport_width,
                    ceil_to_int (image_width * state->zoom));
  gint height = MAX (state->viewport_height,
                     ceil_to_int (image_height * state->zoom));

  gtk_widget_set_size_request (canvas, width, height);
  gtk_widget_queue_draw (canvas);
}

static void
fit_to_viewport (GtkWidget *canvas, CanvasState *state)
{
  GdkPixbuf *image = aurel_editor_document_get_image (state->document);
  gdouble image_width = gdk_pixbuf_get_width (image);
  gdouble image_height = gdk_pixbuf_get_height (image);
  gdouble width = MAX (1, state->viewport_width - 32);
  gdouble height = MAX (1, state->viewport_height - 32);

  state->fit_zoom = CLAMP (MIN (width / image_width, height / image_height),
                           MIN_ZOOM, MAX_FIT_ZOOM);
  state->fit_mode = TRUE;
  state->zoom = state->fit_zoom;
  update_canvas_size (canvas, state);
  if (state->horizontal != NULL)
    gtk_adjustment_set_value (state->horizontal, 0.0);
  if (state->vertical != NULL)
    gtk_adjustment_set_value (state->vertical, 0.0);
  notify_zoom_changed (state);
}

static void
get_image_origin (GtkWidget *canvas, CanvasState *state, gint *origin_x,
                  gint *origin_y)
{
  GtkAllocation allocation;
  GdkPixbuf *image = aurel_editor_document_get_image (state->document);
  gdouble width = gdk_pixbuf_get_width (image) * state->zoom;
  gdouble height = gdk_pixbuf_get_height (image) * state->zoom;

  gtk_widget_get_allocation (canvas, &allocation);
  *origin_x = MAX (0, (allocation.width - ceil_to_int (width)) / 2);
  *origin_y = MAX (0, (allocation.height - ceil_to_int (height)) / 2);
}

static gboolean
apply_pending_scroll (GtkWidget *canvas,
                      GdkFrameClock *frame_clock,
                      gpointer user_data)
{
  CanvasState *state = user_data;
  (void) frame_clock;
  state->scroll_tick_id = 0;
  if (state->horizontal != NULL)
    gtk_adjustment_set_value (state->horizontal, state->pending_h);
  if (state->vertical != NULL)
    gtk_adjustment_set_value (state->vertical, state->pending_v);
  (void) canvas;
  return G_SOURCE_REMOVE;
}

static void
schedule_scroll (GtkWidget *canvas, CanvasState *state,
                 gdouble horizontal, gdouble vertical)
{
  state->pending_h = horizontal;
  state->pending_v = vertical;
  if (state->scroll_tick_id == 0)
    state->scroll_tick_id = gtk_widget_add_tick_callback (
        canvas, apply_pending_scroll, state, NULL);
}

static void
zoom_at_viewport_point (GtkWidget *canvas, CanvasState *state,
                        gdouble factor, gdouble viewport_x,
                        gdouble viewport_y)
{
  gdouble old_zoom = state->zoom;
  gdouble new_zoom = CLAMP (old_zoom * factor, MIN_ZOOM, MAX_ZOOM);
  gdouble old_h = state->horizontal != NULL
                    ? gtk_adjustment_get_value (state->horizontal) : 0.0;
  gdouble old_v = state->vertical != NULL
                    ? gtk_adjustment_get_value (state->vertical) : 0.0;
  gint old_origin_x, old_origin_y;
  gdouble image_x, image_y;

  if (ABS (new_zoom - old_zoom) < 0.0001)
    return;

  get_image_origin (canvas, state, &old_origin_x, &old_origin_y);
  image_x = (old_h + viewport_x - old_origin_x) / old_zoom;
  image_y = (old_v + viewport_y - old_origin_y) / old_zoom;
  state->zoom = new_zoom;
  state->fit_mode = FALSE;
  update_canvas_size (canvas, state);
  notify_zoom_changed (state);
  schedule_scroll (canvas, state,
                   image_x * new_zoom - viewport_x,
                   image_y * new_zoom - viewport_y);
}

static gboolean
draw_annotation (cairo_t *cr, AurelAnnotation *a)
{
  guint i;
  cairo_set_source_rgba (cr, a->color.red, a->color.green,
                         a->color.blue, a->color.alpha);
  cairo_set_line_width (cr, a->width);
  cairo_set_line_cap (cr, a->type == AUREL_ANNOTATION_HIGHLIGHTER
                           ? CAIRO_LINE_CAP_SQUARE : CAIRO_LINE_CAP_ROUND);
  cairo_set_line_join (cr, CAIRO_LINE_JOIN_ROUND);
  if (a->type == AUREL_ANNOTATION_PEN || a->type == AUREL_ANNOTATION_HIGHLIGHTER) {
    if (a->points->len == 0) return FALSE;
    for (i = 0; i < a->points->len; i++) {
      AurelPoint p = g_array_index (a->points, AurelPoint, i);
      if (i == 0) cairo_move_to (cr, p.x, p.y);
      else cairo_line_to (cr, p.x, p.y);
    }
    cairo_stroke (cr);
  } else if (a->type == AUREL_ANNOTATION_RECTANGLE) {
    cairo_rectangle (cr, MIN (a->x1, a->x2), MIN (a->y1, a->y2),
                     fabs (a->x2 - a->x1), fabs (a->y2 - a->y1));
    cairo_stroke (cr);
  } else if (a->type == AUREL_ANNOTATION_ELLIPSE) {
    gdouble x = MIN (a->x1, a->x2), y = MIN (a->y1, a->y2);
    gdouble w = fabs (a->x2 - a->x1), h = fabs (a->y2 - a->y1);
    if (w < 1.0 || h < 1.0) return FALSE;
    cairo_save (cr);
    cairo_translate (cr, x + w / 2.0, y + h / 2.0);
    cairo_scale (cr, w / 2.0, h / 2.0);
    cairo_arc (cr, 0, 0, 1, 0, 2 * G_PI);
    cairo_restore (cr);
    cairo_stroke (cr);
  } else {
    gdouble dx = a->x2 - a->x1, dy = a->y2 - a->y1;
    cairo_move_to (cr, a->x1, a->y1);
    cairo_line_to (cr, a->x2, a->y2);
    cairo_stroke (cr);
    if (a->type == AUREL_ANNOTATION_ARROW) {
      gdouble angle = atan2 (dy, dx), head = MAX (10.0, a->width * 4.0);
      cairo_move_to (cr, a->x2, a->y2);
      cairo_line_to (cr, a->x2 - head * cos (angle - G_PI / 6.0),
                     a->y2 - head * sin (angle - G_PI / 6.0));
      cairo_move_to (cr, a->x2, a->y2);
      cairo_line_to (cr, a->x2 - head * cos (angle + G_PI / 6.0),
                     a->y2 - head * sin (angle + G_PI / 6.0));
      cairo_stroke (cr);
    }
  }
  return TRUE;
}

static gboolean
canvas_draw (GtkWidget *canvas, cairo_t *cr, gpointer user_data)
{
  CanvasState *state = user_data;
  GtkAllocation allocation;
  GdkPixbuf *image = aurel_editor_document_get_image (state->document);
  gint origin_x, origin_y;
  guint i;

  gtk_widget_get_allocation (canvas, &allocation);
  gtk_render_background (gtk_widget_get_style_context (canvas), cr,
                         0, 0, allocation.width, allocation.height);
  get_image_origin (canvas, state, &origin_x, &origin_y);
  cairo_save (cr);
  cairo_translate (cr, origin_x, origin_y);
  cairo_scale (cr, state->zoom, state->zoom);
  gdk_cairo_set_source_pixbuf (cr, image, 0, 0);
  cairo_pattern_set_filter (cairo_get_source (cr), CAIRO_FILTER_BILINEAR);
  cairo_paint (cr);
  cairo_rectangle (cr, 0, 0, gdk_pixbuf_get_width (image),
                   gdk_pixbuf_get_height (image));
  cairo_clip (cr);
  for (i = 0; i < state->annotations->items->len; i++) {
    AurelAnnotation *annotation = g_ptr_array_index (state->annotations->items, i);
    draw_annotation (cr, annotation);
    if ((gint) i == state->annotations->selected &&
        annotation->type != AUREL_ANNOTATION_PEN &&
        annotation->type != AUREL_ANNOTATION_HIGHLIGHTER) {
      gdouble left, top, right, bottom;
      cairo_save (cr);
      aurel_annotation_get_bounds (annotation, &left, &top, &right, &bottom);
      cairo_set_source_rgba (cr, 0.20, 0.48, 0.90, 0.9);
      cairo_set_line_width (cr, 1.0 / state->zoom);
      cairo_set_dash (cr, (gdouble[]) { 4.0 / state->zoom, 3.0 / state->zoom }, 2, 0);
      cairo_rectangle (cr, left - 4, top - 4,
                       right - left + 8, bottom - top + 8);
      cairo_stroke (cr);
      cairo_set_dash (cr, NULL, 0, 0);
      if (annotation->type == AUREL_ANNOTATION_RECTANGLE ||
          annotation->type == AUREL_ANNOTATION_ELLIPSE) {
        const gdouble handles[][2] = {
          { left, top }, { (left + right) / 2, top }, { right, top },
          { right, (top + bottom) / 2 }, { right, bottom },
          { (left + right) / 2, bottom }, { left, bottom },
          { left, (top + bottom) / 2 }
        };
        gdouble size = 8.0 / state->zoom;
        guint h;
        for (h = 0; h < G_N_ELEMENTS (handles); h++) {
          cairo_rectangle (cr, handles[h][0] - size / 2,
                           handles[h][1] - size / 2, size, size);
          cairo_set_source_rgb (cr, 1, 1, 1);
          cairo_fill_preserve (cr);
          cairo_set_source_rgb (cr, 0.20, 0.48, 0.90);
          cairo_stroke (cr);
        }
      } else if (annotation->type == AUREL_ANNOTATION_LINE ||
                 annotation->type == AUREL_ANNOTATION_ARROW) {
        gdouble size = 8.0 / state->zoom;
        cairo_rectangle (cr, annotation->x1 - size / 2,
                         annotation->y1 - size / 2, size, size);
        cairo_set_source_rgb (cr, 1, 1, 1);
        cairo_fill_preserve (cr);
        cairo_set_source_rgb (cr, 0.20, 0.48, 0.90);
        cairo_stroke (cr);
        cairo_rectangle (cr, annotation->x2 - size / 2,
                         annotation->y2 - size / 2, size, size);
        cairo_set_source_rgb (cr, 1, 1, 1);
        cairo_fill_preserve (cr);
        cairo_set_source_rgb (cr, 0.20, 0.48, 0.90);
        cairo_stroke (cr);
      }
      cairo_restore (cr);
    }
  }
  if (state->active_tool == AUREL_EDITOR_TOOL_CROP &&
      (state->crop.dragging || state->crop.has_selection)) {
    gdouble left = MIN (state->crop.x1, state->crop.x2);
    gdouble top = MIN (state->crop.y1, state->crop.y2);
    gdouble width = fabs (state->crop.x2 - state->crop.x1);
    gdouble height = fabs (state->crop.y2 - state->crop.y1);
    cairo_save (cr);
    cairo_rectangle (cr, 0, 0, gdk_pixbuf_get_width (image),
                     gdk_pixbuf_get_height (image));
    cairo_rectangle (cr, left, top, width, height);
    cairo_set_fill_rule (cr, CAIRO_FILL_RULE_EVEN_ODD);
    cairo_set_source_rgba (cr, 0, 0, 0, 0.48);
    cairo_fill (cr);
    cairo_set_source_rgb (cr, 1, 1, 1);
    cairo_set_line_width (cr, 1.5 / state->zoom);
    cairo_set_dash (cr, (gdouble[]) { 6.0 / state->zoom, 4.0 / state->zoom }, 2, 0);
    cairo_rectangle (cr, left, top, width, height);
    cairo_stroke (cr);
    {
      const gdouble handles[][2] = {
        { left, top }, { left + width / 2, top }, { left + width, top },
        { left + width, top + height / 2 }, { left + width, top + height },
        { left + width / 2, top + height }, { left, top + height },
        { left, top + height / 2 }
      };
      gdouble size = 8.0 / state->zoom;
      guint h;
      cairo_set_dash (cr, NULL, 0, 0);
      for (h = 0; h < G_N_ELEMENTS (handles); h++) {
        cairo_rectangle (cr, handles[h][0] - size / 2,
                         handles[h][1] - size / 2, size, size);
        cairo_set_source_rgb (cr, 1, 1, 1);
        cairo_fill_preserve (cr);
        cairo_set_source_rgb (cr, 0.20, 0.48, 0.90);
        cairo_set_line_width (cr, 1.0 / state->zoom);
        cairo_stroke (cr);
      }
    }
    cairo_restore (cr);
  }
  cairo_restore (cr);
  return FALSE;
}

static gboolean
canvas_scroll (GtkWidget *canvas, GdkEventScroll *event, gpointer user_data)
{
  CanvasState *state = user_data;
  gdouble delta_y = 0.0;
  gdouble anchor_x, anchor_y;

  if ((event->state & GDK_CONTROL_MASK) == 0)
    return FALSE;
  if (event->direction == GDK_SCROLL_UP)
    delta_y = -1.0;
  else if (event->direction == GDK_SCROLL_DOWN)
    delta_y = 1.0;
  else if (event->direction == GDK_SCROLL_SMOOTH)
    gdk_event_get_scroll_deltas ((GdkEvent *) event, NULL, &delta_y);
  if (delta_y == 0.0)
    return TRUE;

  anchor_x = event->x - (state->horizontal != NULL
                           ? gtk_adjustment_get_value (state->horizontal) : 0.0);
  anchor_y = event->y - (state->vertical != NULL
                           ? gtk_adjustment_get_value (state->vertical) : 0.0);
  zoom_at_viewport_point (canvas, state,
                          delta_y < 0.0 ? 1.12 : 1.0 / 1.12,
                          anchor_x, anchor_y);
  return TRUE;
}

static gboolean
canvas_button_press (GtkWidget *canvas, GdkEventButton *event,
                     gpointer user_data)
{
  CanvasState *state = user_data;
  gint origin_x, origin_y;
  gdouble x, y;

  if (event->button == GDK_BUTTON_PRIMARY) {
    get_image_origin (canvas, state, &origin_x, &origin_y);
    x = (event->x - origin_x) / state->zoom;
    y = (event->y - origin_y) / state->zoom;
    if (state->active_tool == AUREL_EDITOR_TOOL_CROP) {
      GdkPixbuf *image = aurel_editor_document_get_image (state->document);
      if (x < 0 || y < 0 || x > gdk_pixbuf_get_width (image) ||
          y > gdk_pixbuf_get_height (image))
        return FALSE;
      aurel_crop_tool_press (&state->crop, x, y, state->zoom,
                             gdk_pixbuf_get_width (image),
                             gdk_pixbuf_get_height (image));
      gtk_widget_queue_draw (canvas);
      return TRUE;
    }
    if (x < 0 || y < 0 || x >= gdk_pixbuf_get_width (aurel_editor_document_get_image (state->document)) ||
        y >= gdk_pixbuf_get_height (aurel_editor_document_get_image (state->document)))
      return FALSE;
    state->interaction.modified = FALSE;
    if (state->active_tool == AUREL_EDITOR_TOOL_SELECT)
      aurel_selection_tool_press (state->annotations, &state->interaction,
                                  x, y, state->zoom);
    else if (state->active_tool == AUREL_EDITOR_TOOL_ERASER) {
      if (aurel_eraser_tool_press (state->annotations, x, y))
        record_history (state);
    }
    else if (state->active_tool == AUREL_EDITOR_TOOL_PEN)
      aurel_pen_tool_press (state->annotations, &state->interaction, AUREL_ANNOTATION_PEN,
                            &state->color, state->stroke_width, x, y);
    else if (state->active_tool == AUREL_EDITOR_TOOL_HIGHLIGHTER)
      aurel_highlighter_tool_press (state->annotations, &state->interaction,
                                    &state->color, state->stroke_width * 3, x, y);
    else
      aurel_shapes_tool_press (state->annotations, &state->interaction, state->shape,
                               &state->color, state->stroke_width, x, y);
    gtk_widget_queue_draw (canvas);
    return TRUE;
  }
  if (event->button != GDK_BUTTON_MIDDLE || state->zoom <= state->fit_zoom)
    return FALSE;
  state->panning = TRUE;
  state->pan_start_x = event->x;
  state->pan_start_y = event->y;
  state->pan_start_h = state->horizontal != NULL
                         ? gtk_adjustment_get_value (state->horizontal) : 0.0;
  state->pan_start_v = state->vertical != NULL
                         ? gtk_adjustment_get_value (state->vertical) : 0.0;
  gtk_widget_grab_focus (canvas);
  return TRUE;
}

static void
set_canvas_cursor (GtkWidget *canvas, CanvasState *state, GdkCursorType type)
{
  GdkWindow *window = gtk_widget_get_window (canvas);
  GdkCursor *cursor;
  if (window == NULL || state->cursor_type == type)
    return;
  state->cursor_type = type;
  cursor = gdk_cursor_new_for_display (gtk_widget_get_display (canvas), type);
  gdk_window_set_cursor (window, cursor);
  g_object_unref (cursor);
}

static gboolean
canvas_leave (GtkWidget *canvas, GdkEventCrossing *event, gpointer user_data)
{
  CanvasState *state = user_data;
  (void) event;
  if (state->active_tool == AUREL_EDITOR_TOOL_CROP ||
      state->active_tool == AUREL_EDITOR_TOOL_SELECT)
    set_canvas_cursor (canvas, state, GDK_LEFT_PTR);
  return FALSE;
}

static gboolean
canvas_motion (GtkWidget *canvas, GdkEventMotion *event, gpointer user_data)
{
  CanvasState *state = user_data;
  gint origin_x, origin_y;
  gdouble x, y;

  if ((event->state & GDK_BUTTON1_MASK) != 0 && state->active_tool != AUREL_EDITOR_TOOL_ERASER) {
    get_image_origin (canvas, state, &origin_x, &origin_y);
    x = CLAMP ((event->x - origin_x) / state->zoom, 0,
               gdk_pixbuf_get_width (aurel_editor_document_get_image (state->document)));
    y = CLAMP ((event->y - origin_y) / state->zoom, 0,
               gdk_pixbuf_get_height (aurel_editor_document_get_image (state->document)));
    if (state->active_tool == AUREL_EDITOR_TOOL_CROP) {
      GdkPixbuf *image = aurel_editor_document_get_image (state->document);
      aurel_crop_tool_motion (&state->crop, x, y, state->zoom,
                              gdk_pixbuf_get_width (image),
                              gdk_pixbuf_get_height (image));
      gtk_widget_queue_draw (canvas);
      return TRUE;
    }
    if (state->active_tool == AUREL_EDITOR_TOOL_SELECT)
      aurel_selection_tool_motion (state->annotations, &state->interaction, x, y);
    else if (state->active_tool == AUREL_EDITOR_TOOL_PEN)
      aurel_pen_tool_motion (state->annotations, &state->interaction, x, y);
    else if (state->active_tool == AUREL_EDITOR_TOOL_HIGHLIGHTER)
      aurel_highlighter_tool_motion (state->annotations, &state->interaction, x, y);
    else
      aurel_shapes_tool_motion (state->annotations, &state->interaction, x, y);
    gtk_widget_queue_draw (canvas);
    return TRUE;
  }

  if (state->active_tool == AUREL_EDITOR_TOOL_CROP) {
    get_image_origin (canvas, state, &origin_x, &origin_y);
    x = (event->x - origin_x) / state->zoom;
    y = (event->y - origin_y) / state->zoom;
    set_canvas_cursor (canvas, state,
                       aurel_crop_tool_get_cursor (&state->crop, x, y,
                                                   state->zoom));
    return TRUE;
  }

  if (state->active_tool == AUREL_EDITOR_TOOL_SELECT) {
    get_image_origin (canvas, state, &origin_x, &origin_y);
    x = (event->x - origin_x) / state->zoom;
    y = (event->y - origin_y) / state->zoom;
    set_canvas_cursor (canvas, state,
                       aurel_selection_tool_get_cursor (state->annotations,
                                                        x, y, state->zoom));
  }

  if (!state->panning)
    return FALSE;
  schedule_scroll (canvas, state,
                   state->pan_start_h - (event->x - state->pan_start_x),
                   state->pan_start_v - (event->y - state->pan_start_y));
  return TRUE;
}

static gboolean
canvas_button_release (GtkWidget *canvas, GdkEventButton *event,
                       gpointer user_data)
{
  CanvasState *state = user_data;
  (void) canvas;

  if (event->button != GDK_BUTTON_MIDDLE || !state->panning)
    {
      if (event->button == GDK_BUTTON_PRIMARY) {
        if (state->active_tool == AUREL_EDITOR_TOOL_CROP) {
          aurel_crop_tool_finish (&state->crop);
          gtk_widget_queue_draw (canvas);
          return TRUE;
        }
        if (state->interaction.modified)
          record_history (state);
        state->interaction.active = FALSE;
        state->interaction.modified = FALSE;
        gtk_widget_queue_draw (canvas);
        return TRUE;
      }
      return FALSE;
    }
  state->panning = FALSE;
  return TRUE;
}

GtkWidget *
aurel_editor_canvas_new (AurelEditorDocument *document)
{
  GtkWidget *canvas;
  CanvasState *state;

  g_return_val_if_fail (document != NULL, NULL);
  canvas = gtk_drawing_area_new ();
  state = g_new0 (CanvasState, 1);
  state->document = aurel_editor_document_ref (document);
  state->annotations = aurel_annotation_model_new ();
  state->history = aurel_editor_history_new (
      state->annotations, aurel_editor_document_get_image (document));
  state->saved_state_id = aurel_editor_history_get_state_id (state->history);
  state->active_tool = AUREL_EDITOR_TOOL_SELECT;
  state->cursor_type = GDK_LEFT_PTR;
  state->shape = AUREL_ANNOTATION_RECTANGLE;
  state->stroke_width = 3.0;
  gdk_rgba_parse (&state->color, "#ff3b30");
  state->viewport_width = 640;
  state->viewport_height = 480;
  state->fit_mode = TRUE;
  state->zoom = 1.0;
  state->fit_zoom = 1.0;
  g_object_set_data_full (G_OBJECT (canvas), CANVAS_DATA_KEY, state,
                          canvas_state_free);
  gtk_widget_set_can_focus (canvas, TRUE);
  gtk_widget_add_events (canvas, GDK_SCROLL_MASK | GDK_BUTTON_PRESS_MASK |
                                  GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK |
                                  GDK_LEAVE_NOTIFY_MASK);
  g_signal_connect (canvas, "draw", G_CALLBACK (canvas_draw), state);
  g_signal_connect (canvas, "scroll-event", G_CALLBACK (canvas_scroll), state);
  g_signal_connect (canvas, "button-press-event",
                    G_CALLBACK (canvas_button_press), state);
  g_signal_connect (canvas, "motion-notify-event",
                    G_CALLBACK (canvas_motion), state);
  g_signal_connect (canvas, "leave-notify-event",
                    G_CALLBACK (canvas_leave), state);
  g_signal_connect (canvas, "button-release-event",
                    G_CALLBACK (canvas_button_release), state);
  fit_to_viewport (canvas, state);
  return canvas;
}

void
aurel_editor_canvas_set_tool (GtkWidget *canvas, AurelEditorTool tool)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_if_fail (state != NULL);
  state->interaction.active = FALSE;
  state->active_tool = tool;
  if (tool != AUREL_EDITOR_TOOL_CROP)
    set_canvas_cursor (canvas, state, GDK_LEFT_PTR);
  if (tool != AUREL_EDITOR_TOOL_CROP)
    aurel_crop_tool_cancel (&state->crop);
  if (tool != AUREL_EDITOR_TOOL_SELECT)
    state->annotations->selected = -1;
  gtk_widget_queue_draw (canvas);
}

gboolean
aurel_editor_canvas_apply_crop (GtkWidget *canvas)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_val_if_fail (state != NULL, FALSE);
  if (!aurel_crop_tool_apply (&state->crop, state->document, state->annotations))
    return FALSE;
  state->annotations->selected = -1;
  state->active_tool = AUREL_EDITOR_TOOL_SELECT;
  state->fit_mode = TRUE;
  record_history (state);
  fit_to_viewport (canvas, state);
  notify_zoom_changed (state);
  gtk_widget_queue_draw (canvas);
  return TRUE;
}

void
aurel_editor_canvas_cancel_crop (GtkWidget *canvas)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_if_fail (state != NULL);
  aurel_crop_tool_cancel (&state->crop);
  state->active_tool = AUREL_EDITOR_TOOL_SELECT;
  gtk_widget_queue_draw (canvas);
}

void
aurel_editor_canvas_set_shape (GtkWidget *canvas, AurelAnnotationType shape)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_if_fail (state != NULL);
  state->shape = shape;
  state->active_tool = AUREL_EDITOR_TOOL_SHAPES;
  gtk_widget_queue_draw (canvas);
}

void
aurel_editor_canvas_set_style (GtkWidget *canvas, const GdkRGBA *color,
                               gdouble stroke_width)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_if_fail (state != NULL);
  state->color = *color;
  state->stroke_width = CLAMP (stroke_width, 1.0, 32.0);
}

void
aurel_editor_canvas_delete_selected (GtkWidget *canvas)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_if_fail (state != NULL);
  if (state->annotations->selected >= 0) {
    g_ptr_array_remove_index (state->annotations->items,
                              state->annotations->selected);
    state->annotations->selected = -1;
    record_history (state);
    gtk_widget_queue_draw (canvas);
  }
}

void
aurel_editor_canvas_undo (GtkWidget *canvas)
{
  CanvasState *state = get_canvas_state (canvas);
  AurelEditorSnapshot *restored;
  g_return_if_fail (state != NULL);
  restored = aurel_editor_history_undo (state->history);
  if (restored != NULL) {
    aurel_annotation_model_free (state->annotations);
    state->annotations = restored->annotations;
    restored->annotations = NULL;
    aurel_editor_document_set_image (state->document, restored->image);
    aurel_editor_snapshot_free (restored);
    if (state->fit_mode) fit_to_viewport (canvas, state);
    else update_canvas_size (canvas, state);
    notify_history_changed (state);
    gtk_widget_queue_draw (canvas);
  }
}

void
aurel_editor_canvas_redo (GtkWidget *canvas)
{
  CanvasState *state = get_canvas_state (canvas);
  AurelEditorSnapshot *restored;
  g_return_if_fail (state != NULL);
  restored = aurel_editor_history_redo (state->history);
  if (restored != NULL) {
    aurel_annotation_model_free (state->annotations);
    state->annotations = restored->annotations;
    restored->annotations = NULL;
    aurel_editor_document_set_image (state->document, restored->image);
    aurel_editor_snapshot_free (restored);
    if (state->fit_mode) fit_to_viewport (canvas, state);
    else update_canvas_size (canvas, state);
    notify_history_changed (state);
    gtk_widget_queue_draw (canvas);
  }
}

gboolean
aurel_editor_canvas_is_dirty (GtkWidget *canvas)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_val_if_fail (state != NULL, FALSE);
  return aurel_editor_history_get_state_id (state->history) !=
         state->saved_state_id;
}

void
aurel_editor_canvas_mark_saved (GtkWidget *canvas)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_if_fail (state != NULL);
  state->saved_state_id = aurel_editor_history_get_state_id (state->history);
  notify_history_changed (state);
}

void
aurel_editor_canvas_set_history_changed_callback (
    GtkWidget *canvas, AurelEditorHistoryChangedFunc callback,
    gpointer user_data)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_if_fail (state != NULL);
  state->history_changed = callback;
  state->history_changed_data = user_data;
  notify_history_changed (state);
}

void
aurel_editor_canvas_set_adjustments (GtkWidget *canvas,
                                     GtkAdjustment *horizontal,
                                     GtkAdjustment *vertical)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_if_fail (state != NULL);
  g_set_object (&state->horizontal, horizontal);
  g_set_object (&state->vertical, vertical);
}

void
aurel_editor_canvas_set_viewport (GtkWidget *canvas, gint width, gint height)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_if_fail (state != NULL);
  if (width < 1 || height < 1)
    return;
  state->viewport_width = width;
  state->viewport_height = height;
  if (state->fit_mode)
    fit_to_viewport (canvas, state);
  else
    update_canvas_size (canvas, state);
}

void
aurel_editor_canvas_fit (GtkWidget *canvas)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_if_fail (state != NULL);
  fit_to_viewport (canvas, state);
}

void
aurel_editor_canvas_set_zoom (GtkWidget *canvas, gdouble zoom)
{
  CanvasState *state = get_canvas_state (canvas);
  GtkAdjustment *horizontal;
  GtkAdjustment *vertical;
  gdouble anchor_x, anchor_y;

  g_return_if_fail (state != NULL);
  horizontal = state->horizontal;
  vertical = state->vertical;
  anchor_x = horizontal != NULL ? gtk_adjustment_get_page_size (horizontal) / 2.0
                                : state->viewport_width / 2.0;
  anchor_y = vertical != NULL ? gtk_adjustment_get_page_size (vertical) / 2.0
                              : state->viewport_height / 2.0;
  zoom_at_viewport_point (canvas, state, CLAMP (zoom, MIN_ZOOM, MAX_ZOOM) /
                                             state->zoom,
                          anchor_x, anchor_y);
}

void
aurel_editor_canvas_zoom_by (GtkWidget *canvas, gdouble factor)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_if_fail (state != NULL);
  zoom_at_viewport_point (
      canvas, state, factor,
      state->horizontal != NULL
        ? gtk_adjustment_get_page_size (state->horizontal) / 2.0
        : state->viewport_width / 2.0,
      state->vertical != NULL
        ? gtk_adjustment_get_page_size (state->vertical) / 2.0
        : state->viewport_height / 2.0);
}

gdouble
aurel_editor_canvas_get_zoom (GtkWidget *canvas)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_val_if_fail (state != NULL, 1.0);
  return state->zoom;
}

GdkPixbuf *
aurel_editor_canvas_render_image (GtkWidget *canvas)
{
  CanvasState *state = get_canvas_state (canvas);
  GdkPixbuf *image, *result;
  cairo_surface_t *surface;
  cairo_t *cr;
  guint i;
  g_return_val_if_fail (state != NULL, NULL);
  image = aurel_editor_document_get_image (state->document);
  surface = cairo_image_surface_create (CAIRO_FORMAT_ARGB32,
                                        gdk_pixbuf_get_width (image),
                                        gdk_pixbuf_get_height (image));
  cr = cairo_create (surface);
  gdk_cairo_set_source_pixbuf (cr, image, 0, 0);
  cairo_paint (cr);
  cairo_rectangle (cr, 0, 0, gdk_pixbuf_get_width (image),
                   gdk_pixbuf_get_height (image));
  cairo_clip (cr);
  for (i = 0; i < state->annotations->items->len; i++)
    draw_annotation (cr, g_ptr_array_index (state->annotations->items, i));
  cairo_destroy (cr);
  result = gdk_pixbuf_get_from_surface (surface, 0, 0,
                                       gdk_pixbuf_get_width (image),
                                       gdk_pixbuf_get_height (image));
  cairo_surface_destroy (surface);
  return result;
}

void
aurel_editor_canvas_set_zoom_changed_callback (
    GtkWidget *canvas,
    AurelEditorZoomChangedFunc callback,
    gpointer user_data)
{
  CanvasState *state = get_canvas_state (canvas);
  g_return_if_fail (state != NULL);
  state->zoom_changed = callback;
  state->zoom_changed_data = user_data;
  notify_zoom_changed (state);
}
