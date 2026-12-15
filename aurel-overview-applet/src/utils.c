#include "utils.h"
#include <math.h>

void
utils_rounded_rect (cairo_t *cr, double x, double y, double w, double h, double r)
{
  cairo_new_sub_path (cr);
  cairo_arc (cr, x + w - r, y + r, r, -M_PI / 2, 0);
  cairo_arc (cr, x + w - r, y + h - r, r, 0, M_PI / 2);
  cairo_arc (cr, x + r, y + h - r, r, M_PI / 2, M_PI);
  cairo_arc (cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
  cairo_close_path (cr);
}

WnckHandle *
utils_wnck_handle (void)
{
  static WnckHandle *handle = NULL;

  if (handle == NULL)
    handle = wnck_handle_new (WNCK_CLIENT_TYPE_PAGER);
  return handle;
}

static gboolean
menu_destroy_idle (gpointer menu)
{
  gtk_widget_destroy (GTK_WIDGET (menu));
  g_object_unref (menu);
  return G_SOURCE_REMOVE;
}

/* Destroy later, not inside "selection-done": the chosen item's "activate"
 * handler may still need the menu's data. */
static void
menu_done (GtkMenuShell *shell, gpointer unused)
{
  (void) unused;
  g_idle_add (menu_destroy_idle, shell);
}

void
utils_menu_popup (GtkWidget *menu, const GdkEvent *ev, GtkWidget *anchor)
{
  g_object_ref_sink (menu);
  g_signal_connect (menu, "selection-done", G_CALLBACK (menu_done), NULL);
  gtk_widget_show_all (menu);
  if (ev != NULL)
    gtk_menu_popup_at_pointer (GTK_MENU (menu), ev);
  else
    gtk_menu_popup_at_widget (GTK_MENU (menu), anchor, GDK_GRAVITY_CENTER,
                              GDK_GRAVITY_NORTH_WEST, NULL);
}
