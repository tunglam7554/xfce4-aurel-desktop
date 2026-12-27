/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include "../annotations/annotation.h"
#include "../editor-document.h"

typedef struct {
  gdouble x1, y1, x2, y2;
  gdouble press_x, press_y;
  gdouble start_x1, start_y1, start_x2, start_y2;
  gboolean dragging;
  gboolean has_selection;
  gint drag_mode;
} AurelCropSelection;

void aurel_crop_tool_press (AurelCropSelection *selection,
                            gdouble x, gdouble y, gdouble zoom,
                            gint image_width, gint image_height);
void aurel_crop_tool_motion (AurelCropSelection *selection,
                             gdouble x, gdouble y, gdouble zoom,
                             gint image_width, gint image_height);
GdkCursorType aurel_crop_tool_get_cursor (AurelCropSelection *selection,
                                          gdouble x, gdouble y,
                                          gdouble zoom);
void aurel_crop_tool_finish (AurelCropSelection *selection);
void aurel_crop_tool_cancel (AurelCropSelection *selection);
gboolean aurel_crop_tool_apply (AurelCropSelection *selection,
                                AurelEditorDocument *document,
                                AurelAnnotationModel *annotations);
