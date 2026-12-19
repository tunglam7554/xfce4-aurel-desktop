/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <stdarg.h>

#include "xfce/screenshooter-select.h"
#include "xfce/screenshooter-select-x11.h"
#include "xfce/screenshooter-utils.h"

void
screenshooter_error (const gchar *format, ...)
{
  va_list args;
  gchar *message;

  va_start (args, format);
  message = g_strdup_vprintf (format, args);
  va_end (args);
  g_warning ("%s", message);
  g_free (message);
}

gboolean
screenshooter_select_region (GdkRectangle *region)
{
  return screenshooter_select_region_x11 (region);
}
