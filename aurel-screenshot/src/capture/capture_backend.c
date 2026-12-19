/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "capture_backend.h"

G_DEFINE_INTERFACE (AurelCaptureBackend, aurel_capture_backend, G_TYPE_OBJECT)

static void
aurel_capture_backend_default_init (AurelCaptureBackendInterface *iface)
{
  (void) iface;
}

const gchar *
aurel_capture_backend_get_name (AurelCaptureBackend *self)
{
  g_return_val_if_fail (AUREL_IS_CAPTURE_BACKEND (self), NULL);
  return AUREL_CAPTURE_BACKEND_GET_IFACE (self)->get_name (self);
}

gboolean
aurel_capture_backend_supports (AurelCaptureBackend *self,
                                AurelCaptureMode mode)
{
  g_return_val_if_fail (AUREL_IS_CAPTURE_BACKEND (self), FALSE);
  return AUREL_CAPTURE_BACKEND_GET_IFACE (self)->supports (self, mode);
}

void
aurel_capture_backend_capture_async (AurelCaptureBackend *self,
                                     const AurelCaptureRequest *request,
                                     GCancellable *cancellable,
                                     GAsyncReadyCallback callback,
                                     gpointer user_data)
{
  g_return_if_fail (AUREL_IS_CAPTURE_BACKEND (self));
  g_return_if_fail (request != NULL);
  AUREL_CAPTURE_BACKEND_GET_IFACE (self)->capture_async (
      self, request, cancellable, callback, user_data);
}

AurelCaptureResult *
aurel_capture_backend_capture_finish (AurelCaptureBackend *self,
                                      GAsyncResult *result,
                                      GError **error)
{
  g_return_val_if_fail (AUREL_IS_CAPTURE_BACKEND (self), NULL);
  return AUREL_CAPTURE_BACKEND_GET_IFACE (self)->capture_finish (
      self, result, error);
}

void
aurel_capture_result_free (AurelCaptureResult *result)
{
  if (result == NULL)
    return;
  g_clear_object (&result->image);
  g_free (result);
}
