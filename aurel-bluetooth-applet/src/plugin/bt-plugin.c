/* XFCE Panel plugin: panel button + popup lifecycle. */
#include <gtk/gtk.h>
#include <libxfce4panel/libxfce4panel.h>

#include "../bluetooth/bt-client.h"
#include "../core/bt-constants.h"
#include "../core/bt-log.h"
#include "../ui/bt-popup.h"

typedef struct
{
  XfcePanelPlugin *plugin;
  GtkWidget       *button;
  GtkWidget       *image;
  BtClient        *client;
  BtPopup         *popup;          /* created lazily on first click */
  gint64           hidden_at;      /* monotonic us, to ignore the click that closed us */
} BtPlugin;

/* ------------------------------------------------------------------ panel icon */

static void
plugin_update_icon (BtPlugin *bp)
{
  BtAvailability av = bt_client_get_availability (bp->client);
  gboolean powered = av == BT_AVAILABILITY_READY && bt_client_get_powered (bp->client);
  gboolean scanning = powered && bt_client_get_discovering (bp->client);
  const gchar *names[4];
  const gchar *tip;
  GIcon *icon;

  if (av != BT_AVAILABILITY_READY)
    {
      names[0] = "bluetooth-disabled-symbolic"; names[1] = "bluetooth-symbolic";
      tip = av == BT_AVAILABILITY_NO_SERVICE ? _("Bluetooth service unavailable")
                                             : _("No Bluetooth adapter");
    }
  else if (scanning)
    {
      names[0] = "bluetooth-acquiring-symbolic"; names[1] = "bluetooth-active-symbolic";
      tip = _("Bluetooth: scanning");
    }
  else if (powered)
    {
      names[0] = "bluetooth-active-symbolic"; names[1] = "bluetooth-symbolic";
      tip = _("Bluetooth: on");
    }
  else
    {
      names[0] = "bluetooth-disabled-symbolic"; names[1] = "bluetooth-symbolic";
      tip = _("Bluetooth: off");
    }
  names[2] = "bluetooth-symbolic";
  names[3] = NULL;

  icon = g_themed_icon_new_from_names ((gchar **) names, -1);
  gtk_image_set_from_gicon (GTK_IMAGE (bp->image), icon, GTK_ICON_SIZE_BUTTON);
  gtk_image_set_pixel_size (GTK_IMAGE (bp->image), xfce_panel_plugin_get_icon_size (bp->plugin));
  g_object_unref (icon);

  gtk_widget_set_opacity (bp->image, av == BT_AVAILABILITY_READY ? 1.0 : 0.5);
  gtk_widget_set_tooltip_text (bp->button, tip);
}

static void
on_adapter_changed (BtClient *c, BtPlugin *bp)
{
  plugin_update_icon (bp);
}

static gboolean
on_size_changed (XfcePanelPlugin *plugin, gint size, BtPlugin *bp)
{
  gtk_widget_set_size_request (GTK_WIDGET (plugin), size, size);
  plugin_update_icon (bp);
  return TRUE;
}

/* ------------------------------------------------------------------ popup */

/* Place the popup next to the panel (any edge), then clamp to the current monitor's work area. */
static void
plugin_position_popup (BtPlugin *bp, GtkWidget *window)
{
  GdkDisplay *display = gtk_widget_get_display (bp->button);
  GdkWindow *gw = gtk_widget_get_window (bp->button);
  GdkMonitor *mon = gw != NULL ? gdk_display_get_monitor_at_window (display, gw) : NULL;
  GdkRectangle wa;
  gint x = 0, y = 0;

  xfce_panel_plugin_position_widget (bp->plugin, window, bp->button, &x, &y);

  if (mon == NULL)
    mon = gdk_display_get_primary_monitor (display);
  if (mon != NULL)
    {
      gdk_monitor_get_workarea (mon, &wa);
      x = CLAMP (x, wa.x, MAX (wa.x, wa.x + wa.width - BT_POPUP_WIDTH));
      y = CLAMP (y, wa.y, MAX (wa.y, wa.y + wa.height - BT_POPUP_HEIGHT));
    }
  gtk_window_move (GTK_WINDOW (window), x, y);
}

static void
on_popup_hide (GtkWidget *window, BtPlugin *bp)
{
  bp->hidden_at = g_get_monotonic_time ();
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (bp->button), FALSE);
  xfce_panel_plugin_block_autohide (bp->plugin, FALSE);
}

static void
on_button_toggled (GtkToggleButton *button, BtPlugin *bp)
{
  GtkWidget *window;

  if (!gtk_toggle_button_get_active (button))
    {
      if (bp->popup != NULL)
        gtk_widget_hide (bt_popup_get_window (bp->popup));
      return;
    }

  /* The click that just closed the popup via focus-out must not reopen it. */
  if (g_get_monotonic_time () - bp->hidden_at < 250 * 1000)
    {
      gtk_toggle_button_set_active (button, FALSE);
      return;
    }

  if (bp->popup == NULL)
    {
      bp->popup = bt_popup_new (bp->client);
      g_signal_connect (bt_popup_get_window (bp->popup), "hide", G_CALLBACK (on_popup_hide), bp);
    }

  window = bt_popup_get_window (bp->popup);
  xfce_panel_plugin_block_autohide (bp->plugin, TRUE);
  plugin_position_popup (bp, window);
  gtk_widget_show (window);
  gtk_window_present_with_time (GTK_WINDOW (window), gtk_get_current_event_time ());
}

/* ------------------------------------------------------------------ lifecycle */

static void
on_free_data (XfcePanelPlugin *plugin, BtPlugin *bp)
{
  g_signal_handlers_disconnect_by_data (bp->client, bp);
  if (bp->popup != NULL)
    {
      g_signal_handlers_disconnect_by_data (bt_popup_get_window (bp->popup), bp);
      bt_popup_free (bp->popup);
    }
  bt_client_shutdown (bp->client);
  g_object_unref (bp->client);
  g_free (bp);
}

static void
plugin_construct (XfcePanelPlugin *plugin)
{
  BtPlugin *bp = g_new0 (BtPlugin, 1);

  bp->plugin = plugin;
  bp->client = bt_client_new ();

  bp->button = xfce_panel_create_toggle_button ();
  bp->image = gtk_image_new ();
  gtk_container_add (GTK_CONTAINER (bp->button), bp->image);
  gtk_container_add (GTK_CONTAINER (plugin), bp->button);
  xfce_panel_plugin_add_action_widget (plugin, bp->button);
  gtk_widget_show_all (bp->button);

  g_signal_connect (bp->button, "toggled", G_CALLBACK (on_button_toggled), bp);
  g_signal_connect (plugin, "size-changed", G_CALLBACK (on_size_changed), bp);
  g_signal_connect (plugin, "free-data", G_CALLBACK (on_free_data), bp);
  g_signal_connect (bp->client, "adapter-changed", G_CALLBACK (on_adapter_changed), bp);

  plugin_update_icon (bp);
}

XFCE_PANEL_PLUGIN_REGISTER (plugin_construct);
