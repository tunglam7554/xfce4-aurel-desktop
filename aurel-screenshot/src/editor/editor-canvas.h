/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gtk/gtk.h>

#include "editor-document.h"
#include "annotations/annotation.h"

G_BEGIN_DECLS

typedef void (*AurelEditorZoomChangedFunc) (gdouble zoom, gpointer user_data);
typedef void (*AurelEditorHistoryChangedFunc) (gboolean can_undo,
                                                gboolean can_redo,
                                                gboolean dirty,
                                                gpointer user_data);

typedef enum {
  AUREL_EDITOR_TOOL_SELECT,
  AUREL_EDITOR_TOOL_PEN,
  AUREL_EDITOR_TOOL_HIGHLIGHTER,
  AUREL_EDITOR_TOOL_ERASER,
  AUREL_EDITOR_TOOL_SHAPES,
  AUREL_EDITOR_TOOL_CROP
} AurelEditorTool;

GtkWidget *aurel_editor_canvas_new (AurelEditorDocument *document);
void aurel_editor_canvas_set_adjustments (GtkWidget *canvas,
                                          GtkAdjustment *horizontal,
                                          GtkAdjustment *vertical);
void aurel_editor_canvas_set_viewport (GtkWidget *canvas,
                                       gint width,
                                       gint height);
void aurel_editor_canvas_fit (GtkWidget *canvas);
void aurel_editor_canvas_set_zoom (GtkWidget *canvas, gdouble zoom);
void aurel_editor_canvas_zoom_by (GtkWidget *canvas, gdouble factor);
gdouble aurel_editor_canvas_get_zoom (GtkWidget *canvas);
GdkPixbuf *aurel_editor_canvas_render_image (GtkWidget *canvas);
void aurel_editor_canvas_set_zoom_changed_callback (
    GtkWidget *canvas,
    AurelEditorZoomChangedFunc callback,
    gpointer user_data);
void aurel_editor_canvas_set_tool (GtkWidget *canvas, AurelEditorTool tool);
void aurel_editor_canvas_set_shape (GtkWidget *canvas,
                                    AurelAnnotationType shape);
void aurel_editor_canvas_set_style (GtkWidget *canvas,
                                    const GdkRGBA *color,
                                    gdouble stroke_width);
void aurel_editor_canvas_delete_selected (GtkWidget *canvas);
gboolean aurel_editor_canvas_apply_crop (GtkWidget *canvas);
void aurel_editor_canvas_cancel_crop (GtkWidget *canvas);
void aurel_editor_canvas_undo (GtkWidget *canvas);
void aurel_editor_canvas_redo (GtkWidget *canvas);
gboolean aurel_editor_canvas_is_dirty (GtkWidget *canvas);
void aurel_editor_canvas_mark_saved (GtkWidget *canvas);
void aurel_editor_canvas_set_history_changed_callback (
    GtkWidget *canvas, AurelEditorHistoryChangedFunc callback,
    gpointer user_data);

G_END_DECLS
