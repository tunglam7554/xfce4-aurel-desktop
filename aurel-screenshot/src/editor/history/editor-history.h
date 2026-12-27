/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include "../annotations/annotation.h"
#include <gdk-pixbuf/gdk-pixbuf.h>

typedef struct _AurelEditorHistory AurelEditorHistory;
typedef struct {
  AurelAnnotationModel *annotations;
  GdkPixbuf *image;
  guint64 state_id;
} AurelEditorSnapshot;

AurelEditorHistory *aurel_editor_history_new (AurelAnnotationModel *initial,
                                              GdkPixbuf *image);
void aurel_editor_history_free (AurelEditorHistory *history);
void aurel_editor_history_record (AurelEditorHistory *history,
                                 AurelAnnotationModel *model,
                                 GdkPixbuf *image);
AurelEditorSnapshot *aurel_editor_history_undo (AurelEditorHistory *history);
AurelEditorSnapshot *aurel_editor_history_redo (AurelEditorHistory *history);
void aurel_editor_snapshot_free (AurelEditorSnapshot *snapshot);
gboolean aurel_editor_history_can_undo (AurelEditorHistory *history);
gboolean aurel_editor_history_can_redo (AurelEditorHistory *history);
guint64 aurel_editor_history_get_state_id (AurelEditorHistory *history);
