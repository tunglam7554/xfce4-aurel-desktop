/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "editor-document.h"

struct _AurelEditorDocument {
  gint ref_count;
  GdkPixbuf *image;
};

AurelEditorDocument *
aurel_editor_document_new (GdkPixbuf *image)
{
  AurelEditorDocument *document;

  g_return_val_if_fail (GDK_IS_PIXBUF (image), NULL);
  document = g_new0 (AurelEditorDocument, 1);
  document->ref_count = 1;
  document->image = g_object_ref (image);
  return document;
}

AurelEditorDocument *
aurel_editor_document_ref (AurelEditorDocument *document)
{
  g_return_val_if_fail (document != NULL, NULL);
  g_atomic_int_inc (&document->ref_count);
  return document;
}

void
aurel_editor_document_unref (AurelEditorDocument *document)
{
  if (document == NULL || !g_atomic_int_dec_and_test (&document->ref_count))
    return;
  g_clear_object (&document->image);
  g_free (document);
}

GdkPixbuf *
aurel_editor_document_get_image (AurelEditorDocument *document)
{
  g_return_val_if_fail (document != NULL, NULL);
  return document->image;
}

void
aurel_editor_document_set_image (AurelEditorDocument *document, GdkPixbuf *image)
{
  g_return_if_fail (document != NULL);
  g_return_if_fail (GDK_IS_PIXBUF (image));
  g_set_object (&document->image, image);
}
