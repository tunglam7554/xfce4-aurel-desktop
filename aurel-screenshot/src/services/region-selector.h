/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gtk/gtk.h>

/* A dimmed full-screen layer for dragging out the capture area. The toolbar
 * must be a popup window: it is raised above the layer. The selection is kept while the layer is hidden. */
typedef struct _AurelRegionSelector AurelRegionSelector;

AurelRegionSelector *aurel_region_selector_new (GCallback selected,
                                                gpointer user_data);
void aurel_region_selector_show (AurelRegionSelector *self, GtkWidget *toolbar);
void aurel_region_selector_hide (AurelRegionSelector *self);
/* Root-window coordinates in logical pixels. */
gboolean aurel_region_selector_get_region (AurelRegionSelector *self,
                                           GdkRectangle *region);
void aurel_region_selector_free (AurelRegionSelector *self);
