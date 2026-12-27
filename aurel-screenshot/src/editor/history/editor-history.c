/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "editor-history.h"

struct _AurelEditorHistory {
  GPtrArray *states;
  guint cursor;
  guint64 next_state_id;
};

static AurelEditorSnapshot *
snapshot_new (AurelAnnotationModel *model, GdkPixbuf *image, guint64 state_id)
{
  AurelEditorSnapshot *snapshot = g_new0 (AurelEditorSnapshot, 1);
  snapshot->annotations = aurel_annotation_model_clone (model);
  snapshot->image = g_object_ref (image);
  snapshot->state_id = state_id;
  return snapshot;
}

void
aurel_editor_snapshot_free (AurelEditorSnapshot *snapshot)
{
  if (snapshot == NULL) return;
  aurel_annotation_model_free (snapshot->annotations);
  g_clear_object (&snapshot->image);
  g_free (snapshot);
}

AurelEditorHistory *
aurel_editor_history_new (AurelAnnotationModel *initial, GdkPixbuf *image)
{
  AurelEditorHistory *history = g_new0 (AurelEditorHistory, 1);
  history->states = g_ptr_array_new_with_free_func ((GDestroyNotify) aurel_editor_snapshot_free);
  history->next_state_id = 1;
  g_ptr_array_add (history->states, snapshot_new (initial, image,
                                                  history->next_state_id));
  return history;
}

void
aurel_editor_history_free (AurelEditorHistory *history)
{
  if (history == NULL) return;
  g_ptr_array_unref (history->states);
  g_free (history);
}

void
aurel_editor_history_record (AurelEditorHistory *history,
                             AurelAnnotationModel *model, GdkPixbuf *image)
{
  while (history->states->len > history->cursor + 1)
    g_ptr_array_remove_index (history->states, history->states->len - 1);
  g_ptr_array_add (history->states, snapshot_new (model, image,
                                                  ++history->next_state_id));
  history->cursor = history->states->len - 1;
  if (history->states->len > 101) {
    g_ptr_array_remove_index (history->states, 0);
    history->cursor--;
  }
}

AurelEditorSnapshot *
aurel_editor_history_undo (AurelEditorHistory *history)
{
  if (!aurel_editor_history_can_undo (history)) return NULL;
  history->cursor--;
  AurelEditorSnapshot *stored = g_ptr_array_index (history->states, history->cursor);
  return snapshot_new (stored->annotations, stored->image, stored->state_id);
}

AurelEditorSnapshot *
aurel_editor_history_redo (AurelEditorHistory *history)
{
  if (!aurel_editor_history_can_redo (history)) return NULL;
  history->cursor++;
  AurelEditorSnapshot *stored = g_ptr_array_index (history->states, history->cursor);
  return snapshot_new (stored->annotations, stored->image, stored->state_id);
}

gboolean aurel_editor_history_can_undo (AurelEditorHistory *history) { return history->cursor > 0; }
gboolean aurel_editor_history_can_redo (AurelEditorHistory *history) { return history->cursor + 1 < history->states->len; }

guint64
aurel_editor_history_get_state_id (AurelEditorHistory *history)
{
  AurelEditorSnapshot *snapshot = g_ptr_array_index (history->states,
                                                     history->cursor);
  return snapshot->state_id;
}
