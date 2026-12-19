#pragma once
#include <gtk/gtk.h>
#include "config.h"

/* Bottom-right strip that mirrors the desktop panel's right-hand plugins:
 * [clipboard slot] [wifi] [bluetooth] [volume] [battery] [clock]
 * Geometry comes from the [panel] section of greeter.conf so it can be
 * calibrated to match the real xfce4-panel pixel for pixel. */
GtkWidget *status_bar_new(GreeterConfig *cfg);
