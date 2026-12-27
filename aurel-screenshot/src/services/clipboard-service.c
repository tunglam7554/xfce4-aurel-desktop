/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <gtk/gtk.h>

#include "clipboard-service.h"

void
aurel_clipboard_set_image (GdkDisplay *display, GdkPixbuf *image)
{
  GtkClipboard *clipboard;

  g_return_if_fail (GDK_IS_DISPLAY (display));
  g_return_if_fail (GDK_IS_PIXBUF (image));

  clipboard = gtk_clipboard_get_for_display (display, GDK_SELECTION_CLIPBOARD);
  gtk_clipboard_set_image (clipboard, image);
}

void
aurel_clipboard_store_image (GdkDisplay *display)
{
  GtkClipboard *clipboard;

  g_return_if_fail (GDK_IS_DISPLAY (display));

  clipboard = gtk_clipboard_get_for_display (display, GDK_SELECTION_CLIPBOARD);
  gtk_clipboard_store (clipboard);
}

void
aurel_clipboard_copy_image (GdkDisplay *display, GdkPixbuf *image)
{
  aurel_clipboard_set_image (display, image);
  aurel_clipboard_store_image (display);
}
