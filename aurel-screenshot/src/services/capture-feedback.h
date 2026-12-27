/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gtk/gtk.h>

/* Flashes the screen and plays the shutter sound. Call only after the pixels
 * have been grabbed, so the flash never ends up in the screenshot. */
void aurel_capture_feedback_play (GdkDisplay *display);
