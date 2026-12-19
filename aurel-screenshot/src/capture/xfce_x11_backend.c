/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "xfce_x11_backend.h"

#include <gdk/gdkx.h>

#include "xfce/screenshooter-capture-x11.h"
#include "xfce/screenshooter-global.h"

struct _AurelX11CaptureBackend {
  GObject parent_instance;
};

static void capture_backend_iface_init (AurelCaptureBackendInterface *iface);

G_DEFINE_TYPE_WITH_CODE (AurelX11CaptureBackend, aurel_x11_capture_backend,
                         G_TYPE_OBJECT,
                         G_IMPLEMENT_INTERFACE (AUREL_TYPE_CAPTURE_BACKEND,
                                                capture_backend_iface_init))

static const gchar *
backend_get_name (AurelCaptureBackend *backend)
{
  (void) backend;
  return "X11 (xfce4-screenshooter capture)";
}

static gboolean
backend_supports (AurelCaptureBackend *backend, AurelCaptureMode mode)
{
  (void) backend;
  if (!GDK_IS_X11_DISPLAY (gdk_display_get_default ()))
    return FALSE;

  return mode == AUREL_CAPTURE_SCREEN ||
         mode == AUREL_CAPTURE_ACTIVE_WINDOW ||
         mode == AUREL_CAPTURE_REGION;
}

static gboolean
capture_after_delay (gpointer user_data)
{
  GTask *task = G_TASK (user_data);
  AurelCaptureBackend *backend = g_task_get_source_object (task);
  const AurelCaptureRequest *request = g_task_get_task_data (task);
  GdkPixbuf *pixbuf;
  AurelCaptureResult *result;
  GError *error = NULL;
  gint region;
  gint capture_delay;

  if (g_task_return_error_if_cancelled (task))
    return G_SOURCE_REMOVE;

  if (!GDK_IS_X11_DISPLAY (gdk_display_get_default ())) {
    g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                             "The X11 capture backend requires an X11 display");
    return G_SOURCE_REMOVE;
  }

  switch (request->mode) {
    case AUREL_CAPTURE_SCREEN:
      region = FULLSCREEN;
      break;
    case AUREL_CAPTURE_ACTIVE_WINDOW:
      region = ACTIVE_WINDOW;
      break;
    case AUREL_CAPTURE_REGION:
      region = SELECT;
      break;
    default:
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                               "This capture mode is not supported by X11");
      return G_SOURCE_REMOVE;
  }

  capture_delay = request->mode == AUREL_CAPTURE_REGION
                    ? request->delay_seconds : 0;
  pixbuf = screenshooter_capture_screenshot_x11 (
      region, capture_delay, request->include_cursor,
      request->include_window_border);
  if (pixbuf == NULL) {
    g_task_return_error_if_cancelled (task);
    if (!g_task_get_completed (task)) {
      error = g_error_new_literal (G_IO_ERROR, G_IO_ERROR_FAILED,
                                   "The screenshot capture did not return an image");
      g_task_return_error (task, error);
    }
    return G_SOURCE_REMOVE;
  }

  result = g_new0 (AurelCaptureResult, 1);
  result->image = pixbuf;
  g_task_return_pointer (task, result,
                         (GDestroyNotify) aurel_capture_result_free);
  (void) backend;
  return G_SOURCE_REMOVE;
}

static void
backend_capture_async (AurelCaptureBackend *backend,
                       const AurelCaptureRequest *request,
                       GCancellable *cancellable,
                       GAsyncReadyCallback callback,
                       gpointer user_data)
{
  GTask *task;
  AurelCaptureRequest *request_copy;
  guint delay_seconds;

  task = g_task_new (backend, cancellable, callback, user_data);
  request_copy = g_new (AurelCaptureRequest, 1);
  *request_copy = *request;
  g_task_set_task_data (task, request_copy, g_free);

  /* The XFCE region flow selects first and delays before the actual grab. */
  delay_seconds = request->mode == AUREL_CAPTURE_REGION
                    ? 0 : request->delay_seconds;

  if (delay_seconds > 0)
    g_timeout_add_seconds_full (G_PRIORITY_DEFAULT,
                                delay_seconds,
                                capture_after_delay,
                                task,
                                g_object_unref);
  else
    g_idle_add_full (G_PRIORITY_DEFAULT, capture_after_delay, task,
                     g_object_unref);
}

static AurelCaptureResult *
backend_capture_finish (AurelCaptureBackend *backend,
                        GAsyncResult *result,
                        GError **error)
{
  g_return_val_if_fail (g_task_is_valid (result, backend), NULL);
  return g_task_propagate_pointer (G_TASK (result), error);
}

static void
capture_backend_iface_init (AurelCaptureBackendInterface *iface)
{
  iface->get_name = backend_get_name;
  iface->supports = backend_supports;
  iface->capture_async = backend_capture_async;
  iface->capture_finish = backend_capture_finish;
}

static void
aurel_x11_capture_backend_class_init (AurelX11CaptureBackendClass *klass)
{
  (void) klass;
}

static void
aurel_x11_capture_backend_init (AurelX11CaptureBackend *self)
{
  (void) self;
}

AurelCaptureBackend *
aurel_x11_capture_backend_new (void)
{
  return g_object_new (AUREL_TYPE_X11_CAPTURE_BACKEND, NULL);
}
