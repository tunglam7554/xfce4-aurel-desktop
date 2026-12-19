/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gio/gio.h>
#include <gdk/gdk.h>

G_BEGIN_DECLS

typedef enum {
  AUREL_CAPTURE_SCREEN,
  AUREL_CAPTURE_ACTIVE_WINDOW,
  AUREL_CAPTURE_REGION
} AurelCaptureMode;

typedef struct {
  AurelCaptureMode mode;
  guint delay_seconds;
  gboolean include_cursor;
  gboolean include_window_border;
} AurelCaptureRequest;

typedef struct {
  GdkPixbuf *image;
} AurelCaptureResult;

#define AUREL_TYPE_CAPTURE_BACKEND (aurel_capture_backend_get_type ())
G_DECLARE_INTERFACE (AurelCaptureBackend, aurel_capture_backend,
                     AUREL, CAPTURE_BACKEND, GObject)

struct _AurelCaptureBackendInterface {
  GTypeInterface parent_iface;
  const gchar *(*get_name) (AurelCaptureBackend *self);
  gboolean (*supports) (AurelCaptureBackend *self, AurelCaptureMode mode);
  void (*capture_async) (AurelCaptureBackend *self,
                         const AurelCaptureRequest *request,
                         GCancellable *cancellable,
                         GAsyncReadyCallback callback,
                         gpointer user_data);
  AurelCaptureResult *(*capture_finish) (AurelCaptureBackend *self,
                                        GAsyncResult *result,
                                        GError **error);
};

const gchar *aurel_capture_backend_get_name (AurelCaptureBackend *self);
gboolean aurel_capture_backend_supports (AurelCaptureBackend *self,
                                         AurelCaptureMode mode);
void aurel_capture_backend_capture_async (AurelCaptureBackend *self,
                                         const AurelCaptureRequest *request,
                                         GCancellable *cancellable,
                                         GAsyncReadyCallback callback,
                                         gpointer user_data);
AurelCaptureResult *aurel_capture_backend_capture_finish (
    AurelCaptureBackend *self,
    GAsyncResult *result,
    GError **error);
void aurel_capture_result_free (AurelCaptureResult *result);

G_END_DECLS
