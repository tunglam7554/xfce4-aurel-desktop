/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "editor-tool.h"

/* Kept as a separate tool module so its visual defaults can evolve independently. */
void
aurel_highlighter_tool_press (AurelAnnotationModel *model,
                              AurelToolInteraction *interaction,
                              const GdkRGBA *color, gdouble width,
                              gdouble x, gdouble y)
{
  aurel_pen_tool_press (model, interaction, AUREL_ANNOTATION_HIGHLIGHTER,
                        color, width, x, y);
}

void
aurel_highlighter_tool_motion (AurelAnnotationModel *model,
                               AurelToolInteraction *interaction,
                               gdouble x, gdouble y)
{
  aurel_pen_tool_motion (model, interaction, x, y);
}
