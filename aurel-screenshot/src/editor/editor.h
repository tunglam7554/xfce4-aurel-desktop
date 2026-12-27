/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gtk/gtk.h>

G_BEGIN_DECLS

typedef void (*AurelEditorNewScreenshotFunc) (gpointer user_data);

/* Opens an editor window. The editor retains its own reference to screenshot. */
GtkWidget *aurel_editor_open (GtkApplication *application,
                             GdkPixbuf *screenshot,
                             AurelEditorNewScreenshotFunc new_screenshot,
                             gpointer user_data);

G_END_DECLS
