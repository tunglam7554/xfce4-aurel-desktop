/* make preview && ./preview  -- popup UI with fake services. */
#include <gtk/gtk.h>
#include "core/manager.h"
#include "ui/popup.h"
#include "tests/mock-service.h"

int main (int argc, char **argv)
{
  gtk_init (&argc, &argv);
  CcManager *m = cc_manager_new ();
  cc_manager_add (m, mock_service_new ("Wi-Fi", "network-wireless-symbolic", "network-wireless-offline-symbolic", TRUE, TRUE));
  cc_manager_add (m, mock_service_new ("Bluetooth", "bluetooth-active-symbolic", "bluetooth-disabled-symbolic", FALSE, TRUE));
  cc_manager_add (m, mock_service_new ("Night Light", "night-light-symbolic", "night-light-disabled-symbolic", FALSE, FALSE));
  cc_manager_add (m, mock_service_new ("Do Not Disturb", "notification-disabled-symbolic", "notification-symbolic", FALSE, TRUE));
  cc_manager_start (m);
  CcPopup *p = cc_popup_new (m);
  GtkWindow *w = cc_popup_window (p);
  g_signal_connect (w, "hide", G_CALLBACK (gtk_main_quit), NULL);
  gtk_window_move (w, 40, 40);
  gtk_widget_show (GTK_WIDGET (w));
  if (argc > 1) g_timeout_add_seconds (atoi (argv[1]), (GSourceFunc) gtk_main_quit, NULL);
  gtk_main ();
  cc_popup_free (p);
  cc_manager_free (m);
  return 0;
}
