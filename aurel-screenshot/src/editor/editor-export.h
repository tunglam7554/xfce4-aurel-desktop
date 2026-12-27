/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gtk/gtk.h>

G_BEGIN_DECLS

gboolean aurel_editor_export_image (GtkWindow *parent,
                                    GdkPixbuf *image,
                                    const gchar *current_path,
                                    gboolean force_dialog,
                                    gchar **saved_path);

G_END_DECLS
