/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "editor-export.h"
#include <string.h>

static void
show_save_error (GtkWindow *parent, GError *error)
{
  GtkWidget *message = gtk_message_dialog_new (
      parent, GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE,
      "Could not save screenshot: %s",
      error != NULL ? error->message : "Unknown error");
  gtk_dialog_run (GTK_DIALOG (message));
  gtk_widget_destroy (message);
}

static const gchar *
format_for_path (const gchar *path)
{
  gchar *lower = g_ascii_strdown (path, -1);
  const gchar *format = NULL;
  if (g_str_has_suffix (lower, ".jpg") || g_str_has_suffix (lower, ".jpeg"))
    format = "jpeg";
  else if (g_str_has_suffix (lower, ".png"))
    format = "png";
  g_free (lower);
  return format;
}

static gchar *
path_with_format_extension (const gchar *path, const gchar *format)
{
  gchar *lower = g_ascii_strdown (path, -1);
  gboolean wants_jpeg = g_str_equal (format, "jpeg");
  gboolean has_jpeg = g_str_has_suffix (lower, ".jpg") ||
                      g_str_has_suffix (lower, ".jpeg");
  gboolean has_png = g_str_has_suffix (lower, ".png");
  gchar *base = g_strdup (path);
  gchar *dot = strrchr (base, '.');
  gchar *slash = strrchr (base, G_DIR_SEPARATOR);
  g_free (lower);
  if ((wants_jpeg && has_jpeg) || (!wants_jpeg && has_png))
    return base;
  if (dot != NULL && (slash == NULL || dot > slash) && (has_jpeg || has_png))
    *dot = '\0';
  {
    gchar *result = g_strconcat (base, wants_jpeg ? ".jpg" : ".png", NULL);
    g_free (base);
    return result;
  }
}

static gboolean
save_to_path (GtkWindow *parent, GdkPixbuf *image, const gchar *path,
              const gchar *format)
{
  GdkPixbuf *jpeg_image = NULL;
  GError *error = NULL;
  gboolean saved;

  if (g_str_equal (format, "jpeg") && gdk_pixbuf_get_has_alpha (image)) {
    jpeg_image = gdk_pixbuf_new (GDK_COLORSPACE_RGB, FALSE, 8,
                                 gdk_pixbuf_get_width (image),
                                 gdk_pixbuf_get_height (image));
    gdk_pixbuf_fill (jpeg_image, 0xffffffff);
    gdk_pixbuf_composite (image, jpeg_image, 0, 0,
                          gdk_pixbuf_get_width (image),
                          gdk_pixbuf_get_height (image),
                          0, 0, 1, 1, GDK_INTERP_BILINEAR, 255);
    image = jpeg_image;
  }
  saved = gdk_pixbuf_save (image, path, format, &error, NULL);
  if (!saved)
    show_save_error (parent, error);
  g_clear_error (&error);
  g_clear_object (&jpeg_image);
  return saved;
}

gboolean
aurel_editor_export_image (GtkWindow *parent, GdkPixbuf *image,
                           const gchar *current_path, gboolean force_dialog,
                           gchar **saved_path)
{
  GtkWidget *dialog;
  GtkFileFilter *png_filter, *jpeg_filter, *active_filter;
  gchar *filename = NULL;
  const gchar *format;
  gboolean saved = FALSE;

  g_return_val_if_fail (GTK_IS_WINDOW (parent), FALSE);
  g_return_val_if_fail (GDK_IS_PIXBUF (image), FALSE);
  if (saved_path != NULL) *saved_path = NULL;

  if (current_path != NULL && !force_dialog) {
    format = format_for_path (current_path);
    if (format == NULL) format = "png";
    saved = save_to_path (parent, image, current_path, format);
    if (saved && saved_path != NULL) *saved_path = g_strdup (current_path);
    return saved;
  }

  dialog = gtk_file_chooser_dialog_new (
      force_dialog ? "Save Screenshot As" : "Save Screenshot",
      parent, GTK_FILE_CHOOSER_ACTION_SAVE,
      "_Cancel", GTK_RESPONSE_CANCEL, "_Save", GTK_RESPONSE_ACCEPT, NULL);
  gtk_file_chooser_set_do_overwrite_confirmation (GTK_FILE_CHOOSER (dialog), TRUE);
  if (current_path != NULL)
    gtk_file_chooser_set_filename (GTK_FILE_CHOOSER (dialog), current_path);
  else
    gtk_file_chooser_set_current_name (GTK_FILE_CHOOSER (dialog), "Screenshot.png");

  png_filter = gtk_file_filter_new ();
  gtk_file_filter_set_name (png_filter, "PNG image");
  gtk_file_filter_add_mime_type (png_filter, "image/png");
  gtk_file_chooser_add_filter (GTK_FILE_CHOOSER (dialog), png_filter);
  jpeg_filter = gtk_file_filter_new ();
  gtk_file_filter_set_name (jpeg_filter, "JPEG image");
  gtk_file_filter_add_mime_type (jpeg_filter, "image/jpeg");
  gtk_file_chooser_add_filter (GTK_FILE_CHOOSER (dialog), jpeg_filter);
  gtk_file_chooser_set_filter (GTK_FILE_CHOOSER (dialog), png_filter);

  if (gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_ACCEPT) {
    filename = gtk_file_chooser_get_filename (GTK_FILE_CHOOSER (dialog));
    active_filter = gtk_file_chooser_get_filter (GTK_FILE_CHOOSER (dialog));
    format = active_filter == jpeg_filter ? "jpeg" : "png";
    {
      gchar *with_extension = path_with_format_extension (filename, format);
      g_free (filename);
      filename = with_extension;
    }
    saved = save_to_path (parent, image, filename, format);
    if (saved && saved_path != NULL)
      *saved_path = g_strdup (filename);
  }
  g_free (filename);
  gtk_widget_destroy (dialog);
  return saved;
}
