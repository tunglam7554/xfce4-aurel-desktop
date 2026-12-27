/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <glib.h>

/* Shows the remaining seconds on screen while running a nested main loop.
 * Returns once the number has been removed, ready for the grab. */
void aurel_countdown_run (guint seconds);
