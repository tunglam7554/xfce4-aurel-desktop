/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "annotation.h"
#include <math.h>

AurelAnnotationModel *
aurel_annotation_model_new (void)
{
  AurelAnnotationModel *model = g_new0 (AurelAnnotationModel, 1);
  model->items = g_ptr_array_new_with_free_func ((GDestroyNotify) aurel_annotation_free);
  model->selected = -1;
  return model;
}

void
aurel_annotation_free (AurelAnnotation *annotation)
{
  if (annotation == NULL)
    return;
  g_array_unref (annotation->points);
  g_free (annotation);
}

void
aurel_annotation_model_free (AurelAnnotationModel *model)
{
  if (model == NULL)
    return;
  g_ptr_array_unref (model->items);
  g_free (model);
}

AurelAnnotation *
aurel_annotation_new (AurelAnnotationType type, const GdkRGBA *color,
                      gdouble width, gdouble x, gdouble y)
{
  AurelAnnotation *annotation = g_new0 (AurelAnnotation, 1);
  annotation->type = type;
  annotation->points = g_array_new (FALSE, FALSE, sizeof (AurelPoint));
  annotation->x1 = annotation->x2 = x;
  annotation->y1 = annotation->y2 = y;
  annotation->width = width;
  annotation->color = *color;
  if (type == AUREL_ANNOTATION_PEN || type == AUREL_ANNOTATION_HIGHLIGHTER) {
    AurelPoint point = { x, y };
    g_array_append_val (annotation->points, point);
  }
  if (type == AUREL_ANNOTATION_HIGHLIGHTER)
    annotation->color.alpha = 0.38;
  return annotation;
}

void
aurel_annotation_model_add (AurelAnnotationModel *model,
                            AurelAnnotation *annotation)
{
  g_ptr_array_add (model->items, annotation);
  model->selected = (gint) model->items->len - 1;
}

AurelAnnotationModel *
aurel_annotation_model_clone (AurelAnnotationModel *model)
{
  AurelAnnotationModel *copy = aurel_annotation_model_new ();
  guint i;
  for (i = 0; i < model->items->len; i++) {
    AurelAnnotation *source = g_ptr_array_index (model->items, i);
    AurelAnnotation *item = g_new0 (AurelAnnotation, 1);
    *item = *source;
    item->points = g_array_sized_new (FALSE, FALSE, sizeof (AurelPoint), source->points->len);
    g_array_append_vals (item->points, source->points->data, source->points->len);
    g_ptr_array_add (copy->items, item);
  }
  copy->selected = model->selected;
  return copy;
}

static gdouble
segment_distance (gdouble px, gdouble py, gdouble ax, gdouble ay,
                  gdouble bx, gdouble by)
{
  gdouble dx = bx - ax, dy = by - ay;
  gdouble length2 = dx * dx + dy * dy;
  gdouble t = length2 == 0.0 ? 0.0 : CLAMP (((px - ax) * dx + (py - ay) * dy) / length2, 0.0, 1.0);
  return hypot (px - (ax + t * dx), py - (ay + t * dy));
}

static gboolean
annotation_contains (AurelAnnotation *a, gdouble x, gdouble y)
{
  gdouble left = MIN (a->x1, a->x2), right = MAX (a->x1, a->x2);
  gdouble top = MIN (a->y1, a->y2), bottom = MAX (a->y1, a->y2);
  gdouble tolerance = MAX (8.0, a->width + 5.0);
  guint i;

  if (a->type == AUREL_ANNOTATION_RECTANGLE || a->type == AUREL_ANNOTATION_ELLIPSE)
    return x >= left - tolerance && x <= right + tolerance &&
           y >= top - tolerance && y <= bottom + tolerance;
  if (a->type == AUREL_ANNOTATION_LINE || a->type == AUREL_ANNOTATION_ARROW)
    return segment_distance (x, y, a->x1, a->y1, a->x2, a->y2) <= tolerance;
  for (i = 0; i < a->points->len; i++) {
    AurelPoint p = g_array_index (a->points, AurelPoint, i);
    if (i == 0) {
      if (hypot (x - p.x, y - p.y) <= tolerance) return TRUE;
    } else {
      AurelPoint previous = g_array_index (a->points, AurelPoint, i - 1);
      if (segment_distance (x, y, previous.x, previous.y, p.x, p.y) <= tolerance)
        return TRUE;
    }
  }
  return FALSE;
}

void
aurel_annotation_get_bounds (AurelAnnotation *a, gdouble *left, gdouble *top,
                             gdouble *right, gdouble *bottom)
{
  guint i;
  gdouble x1 = MIN (a->x1, a->x2), y1 = MIN (a->y1, a->y2);
  gdouble x2 = MAX (a->x1, a->x2), y2 = MAX (a->y1, a->y2);
  for (i = 0; i < a->points->len; i++) {
    AurelPoint p = g_array_index (a->points, AurelPoint, i);
    x1 = MIN (x1, p.x); y1 = MIN (y1, p.y);
    x2 = MAX (x2, p.x); y2 = MAX (y2, p.y);
  }
  *left = x1; *top = y1; *right = x2; *bottom = y2;
}

gint
aurel_annotation_model_hit_test (AurelAnnotationModel *model, gdouble x, gdouble y)
{
  gint i;
  for (i = (gint) model->items->len - 1; i >= 0; i--)
    if (annotation_contains (g_ptr_array_index (model->items, i), x, y))
      return i;
  return -1;
}
