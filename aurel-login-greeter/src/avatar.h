#pragma once
#include <gtk/gtk.h>

/* Round avatar. image_path may be NULL -> initial letter of label on a soft circle. */
GtkWidget *avatar_new(const char *image_path, const char *label, int size);
