/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include "capture_backend.h"

G_BEGIN_DECLS

#define AUREL_TYPE_X11_CAPTURE_BACKEND (aurel_x11_capture_backend_get_type ())
G_DECLARE_FINAL_TYPE (AurelX11CaptureBackend, aurel_x11_capture_backend,
                      AUREL, X11_CAPTURE_BACKEND, GObject)

AurelCaptureBackend *aurel_x11_capture_backend_new (void);

G_END_DECLS
