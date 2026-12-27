/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gdk/gdk.h>

G_BEGIN_DECLS

void aurel_clipboard_set_image (GdkDisplay *display, GdkPixbuf *image);
void aurel_clipboard_store_image (GdkDisplay *display);
void aurel_clipboard_copy_image (GdkDisplay *display, GdkPixbuf *image);

G_END_DECLS
