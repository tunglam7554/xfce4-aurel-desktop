#ifndef UTILS_H
#define UTILS_H
#include <cairo.h>
#include <gtk/gtk.h>

#define WNCK_I_KNOW_THIS_IS_UNSTABLE 1
#include <libwnck/libwnck.h>

/* One shared libwnck handle (pager client type) for the whole plugin; replaces
 * the deprecated wnck_set_client_type() / wnck_screen_get_default() /
 * wnck_window_get(). Needs libwnck >= 40. */
WnckHandle *utils_wnck_handle (void);

/* Show a context menu and destroy it when it is dismissed. With an event the
 * menu opens at the pointer, otherwise next to the anchor widget (keyboard). */
void utils_menu_popup (GtkWidget *menu, const GdkEvent *ev, GtkWidget *anchor);

void utils_rounded_rect (cairo_t *cr, double x, double y, double w, double h, double r);

#endif
