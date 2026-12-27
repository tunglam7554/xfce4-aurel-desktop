/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gdk-pixbuf/gdk-pixbuf.h>

G_BEGIN_DECLS

typedef struct _AurelEditorDocument AurelEditorDocument;

AurelEditorDocument *aurel_editor_document_new (GdkPixbuf *image);
AurelEditorDocument *aurel_editor_document_ref (AurelEditorDocument *document);
void aurel_editor_document_unref (AurelEditorDocument *document);
GdkPixbuf *aurel_editor_document_get_image (AurelEditorDocument *document);
void aurel_editor_document_set_image (AurelEditorDocument *document,
                                      GdkPixbuf *image);

G_END_DECLS
