/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "editor-tool.h"

gboolean
aurel_eraser_tool_press (AurelAnnotationModel *model, gdouble x, gdouble y)
{
  gint hit = aurel_annotation_model_hit_test (model, x, y);
  if (hit >= 0) {
    g_ptr_array_remove_index (model->items, hit);
    if (model->selected == hit) model->selected = -1;
    else if (model->selected > hit) model->selected--;
    return TRUE;
  }
  return FALSE;
}
