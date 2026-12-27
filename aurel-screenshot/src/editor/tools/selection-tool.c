/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "editor-tool.h"
#include <math.h>

enum {
  HANDLE_NONE = -1,
  HANDLE_NW, HANDLE_N, HANDLE_NE, HANDLE_E,
  HANDLE_SE, HANDLE_S, HANDLE_SW, HANDLE_W,
  HANDLE_START, HANDLE_END
};

static gint
shape_resize_handle (AurelAnnotation *a, gdouble x, gdouble y, gdouble radius)
{
  gdouble left, top, right, bottom;
  if (a->type == AUREL_ANNOTATION_LINE || a->type == AUREL_ANNOTATION_ARROW) {
    if (hypot (x - a->x1, y - a->y1) <= radius) return HANDLE_START;
    if (hypot (x - a->x2, y - a->y2) <= radius) return HANDLE_END;
    return HANDLE_NONE;
  }
  if (a->type != AUREL_ANNOTATION_RECTANGLE &&
      a->type != AUREL_ANNOTATION_ELLIPSE)
    return HANDLE_NONE;
  aurel_annotation_get_bounds (a, &left, &top, &right, &bottom);
  {
    const gdouble xs[] = { left, (left + right) / 2, right, right,
                           right, (left + right) / 2, left, left };
    const gdouble ys[] = { top, top, top, (top + bottom) / 2,
                           bottom, bottom, bottom, (top + bottom) / 2 };
    guint i;
    for (i = 0; i < G_N_ELEMENTS (xs); i++)
      if (fabs (x - xs[i]) <= radius && fabs (y - ys[i]) <= radius)
        return i;
  }
  return HANDLE_NONE;
}

GdkCursorType
aurel_selection_tool_get_cursor (AurelAnnotationModel *model,
                                 gdouble x, gdouble y, gdouble zoom)
{
  AurelAnnotation *a;
  gint handle;
  if (model->selected < 0 || model->selected >= (gint) model->items->len)
    return GDK_LEFT_PTR;
  a = g_ptr_array_index (model->items, model->selected);
  handle = shape_resize_handle (a, x, y, 8.0 / MAX (zoom, 0.01));
  switch (handle) {
  case HANDLE_NW:
  case HANDLE_SE:
    return GDK_SIZING;
  case HANDLE_NE:
  case HANDLE_SW:
    return GDK_SIZING;
  case HANDLE_N:
  case HANDLE_S:
    return GDK_SB_V_DOUBLE_ARROW;
  case HANDLE_E:
  case HANDLE_W:
    return GDK_SB_H_DOUBLE_ARROW;
  case HANDLE_START:
  case HANDLE_END:
    return GDK_CROSSHAIR;
  default:
    return aurel_annotation_model_hit_test (model, x, y) == model->selected
             ? GDK_FLEUR : GDK_LEFT_PTR;
  }
}

void
aurel_selection_tool_press (AurelAnnotationModel *model,
                            AurelToolInteraction *interaction,
                            gdouble x, gdouble y, gdouble zoom)
{
  AurelAnnotation *a;
  model->selected = aurel_annotation_model_hit_test (model, x, y);
  interaction->annotation_index = model->selected;
  interaction->last_x = x;
  interaction->last_y = y;
  interaction->modified = FALSE;
  interaction->resize_handle = HANDLE_NONE;
  interaction->active = model->selected >= 0;
  if (!interaction->active)
    return;
  a = g_ptr_array_index (model->items, model->selected);
  interaction->resize_handle = shape_resize_handle (a, x, y,
                                                     8.0 / MAX (zoom, 0.01));
  if (a->type == AUREL_ANNOTATION_RECTANGLE ||
      a->type == AUREL_ANNOTATION_ELLIPSE) {
    gdouble left, top, right, bottom;
    aurel_annotation_get_bounds (a, &left, &top, &right, &bottom);
    a->x1 = left; a->y1 = top; a->x2 = right; a->y2 = bottom;
  }
  interaction->start_x1 = a->x1;
  interaction->start_y1 = a->y1;
  interaction->start_x2 = a->x2;
  interaction->start_y2 = a->y2;
}

void
aurel_selection_tool_motion (AurelAnnotationModel *model,
                             AurelToolInteraction *interaction,
                             gdouble x, gdouble y)
{
  AurelAnnotation *a;
  gdouble dx, dy;
  guint i;
  if (!interaction->active || interaction->annotation_index < 0)
    return;
  a = g_ptr_array_index (model->items, interaction->annotation_index);
  if (interaction->resize_handle >= HANDLE_NW &&
      interaction->resize_handle <= HANDLE_W) {
    gint h = interaction->resize_handle;
    if (h == HANDLE_NW || h == HANDLE_N || h == HANDLE_NE || h == HANDLE_W)
      a->x1 = MIN (MAX (0.0, x), interaction->start_x2 - 1.0);
    else if (h == HANDLE_NE || h == HANDLE_E || h == HANDLE_SE)
      a->x2 = MAX (x, interaction->start_x1 + 1.0);
    if (h == HANDLE_NW || h == HANDLE_N || h == HANDLE_NE)
      a->y1 = MIN (MAX (0.0, y), interaction->start_y2 - 1.0);
    else if (h == HANDLE_SW || h == HANDLE_S || h == HANDLE_SE)
      a->y2 = MAX (y, interaction->start_y1 + 1.0);
  } else if (interaction->resize_handle == HANDLE_START) {
    a->x1 = x; a->y1 = y;
  } else if (interaction->resize_handle == HANDLE_END) {
    a->x2 = x; a->y2 = y;
  } else {
    dx = x - interaction->last_x;
    dy = y - interaction->last_y;
    a->x1 += dx; a->x2 += dx; a->y1 += dy; a->y2 += dy;
    for (i = 0; i < a->points->len; i++) {
      AurelPoint *p = &g_array_index (a->points, AurelPoint, i);
      p->x += dx; p->y += dy;
    }
  }
  interaction->last_x = x;
  interaction->last_y = y;
  interaction->modified = TRUE;
}
