/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include "../annotations/annotation.h"

typedef struct {
  gboolean active;
  gdouble last_x;
  gdouble last_y;
  gint annotation_index;
  gboolean modified;
  gint resize_handle;
  gdouble start_x1, start_y1, start_x2, start_y2;
} AurelToolInteraction;

void aurel_pen_tool_press (AurelAnnotationModel *, AurelToolInteraction *, AurelAnnotationType, const GdkRGBA *, gdouble, gdouble, gdouble);
void aurel_pen_tool_motion (AurelAnnotationModel *, AurelToolInteraction *, gdouble, gdouble);
void aurel_highlighter_tool_press (AurelAnnotationModel *, AurelToolInteraction *, const GdkRGBA *, gdouble, gdouble, gdouble);
void aurel_highlighter_tool_motion (AurelAnnotationModel *, AurelToolInteraction *, gdouble, gdouble);
void aurel_shapes_tool_press (AurelAnnotationModel *, AurelToolInteraction *, AurelAnnotationType, const GdkRGBA *, gdouble, gdouble, gdouble);
void aurel_shapes_tool_motion (AurelAnnotationModel *, AurelToolInteraction *, gdouble, gdouble);
void aurel_selection_tool_press (AurelAnnotationModel *, AurelToolInteraction *, gdouble, gdouble, gdouble);
void aurel_selection_tool_motion (AurelAnnotationModel *, AurelToolInteraction *, gdouble, gdouble);
GdkCursorType aurel_selection_tool_get_cursor (AurelAnnotationModel *, gdouble, gdouble, gdouble);
gboolean aurel_eraser_tool_press (AurelAnnotationModel *, gdouble, gdouble);

