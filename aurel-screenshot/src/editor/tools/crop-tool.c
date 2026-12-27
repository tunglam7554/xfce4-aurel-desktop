/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "crop-tool.h"
#include <math.h>

enum {
  CROP_DRAG_CREATE,
  CROP_DRAG_MOVE,
  CROP_DRAG_NW,
  CROP_DRAG_N,
  CROP_DRAG_NE,
  CROP_DRAG_E,
  CROP_DRAG_SE,
  CROP_DRAG_S,
  CROP_DRAG_SW,
  CROP_DRAG_W
};

static gint
hit_resize_handle (AurelCropSelection *selection, gdouble x, gdouble y,
                   gdouble radius)
{
  const gdouble xs[] = { selection->x1, (selection->x1 + selection->x2) / 2,
                         selection->x2, selection->x2, selection->x2,
                         (selection->x1 + selection->x2) / 2,
                         selection->x1, selection->x1 };
  const gdouble ys[] = { selection->y1, selection->y1, selection->y1,
                         (selection->y1 + selection->y2) / 2, selection->y2,
                         selection->y2, selection->y2,
                         (selection->y1 + selection->y2) / 2 };
  const gint handles[] = { CROP_DRAG_NW, CROP_DRAG_N, CROP_DRAG_NE,
                           CROP_DRAG_E, CROP_DRAG_SE, CROP_DRAG_S,
                           CROP_DRAG_SW, CROP_DRAG_W };
  guint i;
  for (i = 0; i < G_N_ELEMENTS (handles); i++)
    if (fabs (x - xs[i]) <= radius && fabs (y - ys[i]) <= radius)
      return handles[i];
  return -1;
}

GdkCursorType
aurel_crop_tool_get_cursor (AurelCropSelection *selection, gdouble x, gdouble y,
                            gdouble zoom)
{
  gint handle;
  if (!selection->has_selection)
    return GDK_CROSSHAIR;
  handle = hit_resize_handle (selection, x, y, 8.0 / MAX (zoom, 0.01));
  switch (handle) {
  case CROP_DRAG_NW:
  case CROP_DRAG_NE:
  case CROP_DRAG_SE:
  case CROP_DRAG_SW:
    return GDK_SIZING;
  case CROP_DRAG_N:
  case CROP_DRAG_S:
    return GDK_SB_V_DOUBLE_ARROW;
  case CROP_DRAG_E:
  case CROP_DRAG_W:
    return GDK_SB_H_DOUBLE_ARROW;
  default:
    if (x >= selection->x1 && x <= selection->x2 &&
        y >= selection->y1 && y <= selection->y2)
      return GDK_FLEUR;
    return GDK_CROSSHAIR;
  }
}

void
aurel_crop_tool_press (AurelCropSelection *selection, gdouble x, gdouble y,
                       gdouble zoom, gint image_width, gint image_height)
{
  gint handle = -1;
  if (selection->has_selection)
    handle = hit_resize_handle (selection, x, y, 8.0 / MAX (zoom, 0.01));
  if (handle >= 0) {
    selection->drag_mode = handle;
  } else if (selection->has_selection &&
             x >= selection->x1 && x <= selection->x2 &&
             y >= selection->y1 && y <= selection->y2) {
    selection->drag_mode = CROP_DRAG_MOVE;
  } else {
    selection->drag_mode = CROP_DRAG_CREATE;
    selection->x1 = CLAMP (x, 0, image_width);
    selection->x2 = selection->x1;
    selection->y1 = CLAMP (y, 0, image_height);
    selection->y2 = selection->y1;
    selection->has_selection = FALSE;
  }
  selection->press_x = x;
  selection->press_y = y;
  selection->start_x1 = selection->x1;
  selection->start_y1 = selection->y1;
  selection->start_x2 = selection->x2;
  selection->start_y2 = selection->y2;
  selection->dragging = TRUE;
}

void
aurel_crop_tool_motion (AurelCropSelection *selection, gdouble x, gdouble y,
                        gdouble zoom, gint image_width, gint image_height)
{
  gdouble dx, dy, min_width = 1.0 / MAX (zoom, 0.01);
  (void) zoom;
  if (!selection->dragging) return;
  dx = x - selection->press_x;
  dy = y - selection->press_y;
  if (selection->drag_mode == CROP_DRAG_CREATE) {
    selection->x2 = CLAMP (x, 0, image_width);
    selection->y2 = CLAMP (y, 0, image_height);
    return;
  }
  if (selection->drag_mode == CROP_DRAG_MOVE) {
    dx = CLAMP (dx, -selection->start_x1,
                image_width - selection->start_x2);
    dy = CLAMP (dy, -selection->start_y1,
                image_height - selection->start_y2);
    selection->x1 = selection->start_x1 + dx;
    selection->x2 = selection->start_x2 + dx;
    selection->y1 = selection->start_y1 + dy;
    selection->y2 = selection->start_y2 + dy;
    return;
  }
  switch (selection->drag_mode) {
  case CROP_DRAG_NW:
  case CROP_DRAG_W:
  case CROP_DRAG_SW:
    selection->x1 = CLAMP (selection->start_x1 + dx, 0,
                           selection->start_x2 - min_width);
    break;
  case CROP_DRAG_NE:
  case CROP_DRAG_E:
  case CROP_DRAG_SE:
    selection->x2 = CLAMP (selection->start_x2 + dx,
                           selection->start_x1 + min_width, image_width);
    break;
  }
  switch (selection->drag_mode) {
  case CROP_DRAG_NW:
  case CROP_DRAG_N:
  case CROP_DRAG_NE:
    selection->y1 = CLAMP (selection->start_y1 + dy, 0,
                           selection->start_y2 - min_width);
    break;
  case CROP_DRAG_SW:
  case CROP_DRAG_S:
  case CROP_DRAG_SE:
    selection->y2 = CLAMP (selection->start_y2 + dy,
                           selection->start_y1 + min_width, image_height);
    break;
  }
}

void
aurel_crop_tool_finish (AurelCropSelection *selection)
{
  selection->dragging = FALSE;
  if (selection->drag_mode == CROP_DRAG_CREATE) {
    gdouble x1 = MIN (selection->x1, selection->x2);
    gdouble y1 = MIN (selection->y1, selection->y2);
    gdouble x2 = MAX (selection->x1, selection->x2);
    gdouble y2 = MAX (selection->y1, selection->y2);
    selection->x1 = x1; selection->y1 = y1;
    selection->x2 = x2; selection->y2 = y2;
  }
  selection->has_selection = selection->x2 - selection->x1 >= 1.0 &&
                             selection->y2 - selection->y1 >= 1.0;
}

void
aurel_crop_tool_cancel (AurelCropSelection *selection)
{
  selection->dragging = FALSE;
  selection->has_selection = FALSE;
  selection->drag_mode = CROP_DRAG_CREATE;
}

gboolean
aurel_crop_tool_apply (AurelCropSelection *selection,
                       AurelEditorDocument *document,
                       AurelAnnotationModel *annotations)
{
  GdkPixbuf *image, *cropped;
  gint left, top, right, bottom;
  guint i;

  if (!selection->has_selection) return FALSE;
  image = aurel_editor_document_get_image (document);
  left = CLAMP ((gint) floor (MIN (selection->x1, selection->x2)),
                0, gdk_pixbuf_get_width (image));
  top = CLAMP ((gint) floor (MIN (selection->y1, selection->y2)),
               0, gdk_pixbuf_get_height (image));
  right = CLAMP ((gint) ceil (MAX (selection->x1, selection->x2)),
                 0, gdk_pixbuf_get_width (image));
  bottom = CLAMP ((gint) ceil (MAX (selection->y1, selection->y2)),
                  0, gdk_pixbuf_get_height (image));
  if (right <= left || bottom <= top) return FALSE;

  cropped = gdk_pixbuf_new_subpixbuf (image, left, top, right - left, bottom - top);
  aurel_editor_document_set_image (document, cropped);
  g_object_unref (cropped);

  for (i = 0; i < annotations->items->len; i++) {
    AurelAnnotation *a = g_ptr_array_index (annotations->items, i);
    guint p;
    a->x1 -= left; a->x2 -= left;
    a->y1 -= top; a->y2 -= top;
    for (p = 0; p < a->points->len; p++) {
      AurelPoint *point = &g_array_index (a->points, AurelPoint, p);
      point->x -= left;
      point->y -= top;
    }
  }
  aurel_crop_tool_cancel (selection);
  return TRUE;
}
