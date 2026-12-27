/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "editor-tool.h"

void
aurel_shapes_tool_press (AurelAnnotationModel *model, AurelToolInteraction *interaction,
                         AurelAnnotationType type, const GdkRGBA *color,
                         gdouble width, gdouble x, gdouble y)
{
  aurel_annotation_model_add (model, aurel_annotation_new (type, color, width, x, y));
  interaction->active = TRUE;
  interaction->modified = TRUE;
  interaction->annotation_index = (gint) model->items->len - 1;
}

void
aurel_shapes_tool_motion (AurelAnnotationModel *model, AurelToolInteraction *interaction,
                          gdouble x, gdouble y)
{
  AurelAnnotation *annotation;
  if (!interaction->active || interaction->annotation_index < 0)
    return;
  annotation = g_ptr_array_index (model->items, interaction->annotation_index);
  annotation->x2 = x;
  annotation->y2 = y;
}
