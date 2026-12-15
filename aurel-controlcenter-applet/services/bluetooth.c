/* Bluetooth radio power via BlueZ's D-Bus API (system bus).
 *   org.bluez  ObjectManager at "/"  -> find first org.bluez.Adapter1
 *   Adapter1.Powered (rw)
 * Event driven: name watch + ObjectManager Interfaces{Added,Removed} +
 * PropertiesChanged on the adapter. No polling. */
#include "services/services.h"
#include "services/dbus-util.h"

#define BZ_NAME    "org.bluez"
#define BZ_ADAPTER "org.bluez.Adapter1"
#define BZ_DEVICE  "org.bluez.Device1"

typedef struct {
  GCancellable    *cancel;
  GDBusConnection *conn;
  guint            watch_id;
  guint            sub_props;
  guint            sub_device;
  guint            sub_added;
  guint            sub_removed;
  gchar           *adapter;   /* object path of the adapter in use */
  gchar           *connected_detail;
  gboolean         powered;
} Priv;

static void
apply (CcService *s)
{
  Priv *p = s->priv;
  if (p->adapter)
    {
      cc_service_set_detail (s, p->powered ? p->connected_detail : NULL);
      cc_service_update (s, CC_AVAIL_AVAILABLE, p->powered, NULL);
    }
  else
    {
      cc_service_set_detail (s, NULL);
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE,
                         "No Bluetooth adapter found");
    }
}

static void
on_props_changed (GDBusConnection *c, const gchar *sender, const gchar *path,
                  const gchar *iface, const gchar *signal, GVariant *params,
                  gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  gboolean b;
  GVariant *changed;

  if (g_strcmp0 (path, p->adapter) != 0)
    return;
  changed = g_variant_get_child_value (params, 1);
  if (g_variant_lookup (changed, "Powered", "b", &b))
    {
      p->powered = b;
      apply (s);
    }
  g_variant_unref (changed);
}

static void scan_adapters (CcService *s);

static void
on_device_props_changed (GDBusConnection *c, const gchar *sender,
                         const gchar *path, const gchar *iface,
                         const gchar *signal, GVariant *params, gpointer data)
{
  GVariant *changed = g_variant_get_child_value (params, 1);
  const gchar *keys[] = { "Connected", "Alias", "Name", NULL };
  gboolean relevant = FALSE;

  for (guint i = 0; keys[i] != NULL; i++)
    {
      GVariant *value = g_variant_lookup_value (changed, keys[i], NULL);
      if (value)
        {
          relevant = TRUE;
          g_variant_unref (value);
          break;
        }
    }
  g_variant_unref (changed);
  if (relevant)
    scan_adapters (data);
}

static void
managed_objects_done (GObject *src, GAsyncResult *res, gpointer data)
{
  GError *err = NULL;
  GVariant *ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &err);
  CcService *s;
  Priv *p;
  GVariant *objs;
  GVariantIter it;
  const gchar *path;
  GVariant *ifaces;
  gchar *first_device = NULL;
  guint connected_count = 0;

  if (err && g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    {
      g_error_free (err);
      return;
    }
  s = data;
  p = s->priv;
  g_clear_pointer (&p->adapter, g_free);
  g_clear_pointer (&p->connected_detail, g_free);
  p->powered = FALSE;

  if (ret)
    {
      objs = g_variant_get_child_value (ret, 0);
      g_variant_iter_init (&it, objs);
      while (g_variant_iter_next (&it, "{&o@a{sa{sv}}}", &path, &ifaces))
        {
          GVariant *adapter = g_variant_lookup_value (
              ifaces, BZ_ADAPTER, G_VARIANT_TYPE ("a{sv}"));
          GVariant *device = g_variant_lookup_value (
              ifaces, BZ_DEVICE, G_VARIANT_TYPE ("a{sv}"));

          if (adapter && !p->adapter)
            {
              gboolean b = FALSE;
              g_variant_lookup (adapter, "Powered", "b", &b);
              p->adapter = g_strdup (path);
              p->powered = b;
            }
          if (device)
            {
              gboolean connected = FALSE;
              g_variant_lookup (device, "Connected", "b", &connected);
              if (connected)
                {
                  const gchar *name = NULL;
                  if (!g_variant_lookup (device, "Alias", "&s", &name) ||
                      name == NULL || *name == '\0')
                    g_variant_lookup (device, "Name", "&s", &name);
                  if (connected_count == 0 && name && *name)
                    first_device = g_strdup (name);
                  connected_count++;
                }
              g_variant_unref (device);
            }
          g_clear_pointer (&adapter, g_variant_unref);
          g_variant_unref (ifaces);
        }
      if (connected_count == 1)
        p->connected_detail = g_strdup (first_device ? first_device :
                                                         "Connected device");
      else if (connected_count > 1)
        p->connected_detail = g_strdup_printf ("%u devices", connected_count);
      g_variant_unref (objs);
      g_variant_unref (ret);
    }
  else
    g_clear_error (&err);
  g_free (first_device);
  apply (s);
}

static void
scan_adapters (CcService *s)
{
  Priv *p = s->priv;
  if (!p->conn)
    return;
  g_dbus_connection_call (p->conn, BZ_NAME, "/", "org.freedesktop.DBus.ObjectManager",
                          "GetManagedObjects", NULL, G_VARIANT_TYPE ("(a{oa{sa{sv}}})"),
                          G_DBUS_CALL_FLAGS_NONE, -1, p->cancel, managed_objects_done, s);
}

static void
on_objects_changed (GDBusConnection *c, const gchar *sender, const gchar *path,
                    const gchar *iface, const gchar *signal, GVariant *params,
                    gpointer data)
{
  scan_adapters (data);   /* adapter plugged / removed: re-evaluate */
}

static void
unsubscribe_all (Priv *p)
{
  if (p->conn)
    {
      if (p->sub_props)   g_dbus_connection_signal_unsubscribe (p->conn, p->sub_props);
      if (p->sub_device)  g_dbus_connection_signal_unsubscribe (p->conn, p->sub_device);
      if (p->sub_added)   g_dbus_connection_signal_unsubscribe (p->conn, p->sub_added);
      if (p->sub_removed) g_dbus_connection_signal_unsubscribe (p->conn, p->sub_removed);
    }
  p->sub_props = p->sub_device = p->sub_added = p->sub_removed = 0;
}

static void
name_appeared (GDBusConnection *conn, const gchar *name, const gchar *owner, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;

  unsubscribe_all (p);
  g_clear_object (&p->conn);
  p->conn = g_object_ref (conn);

  p->sub_props = g_dbus_connection_signal_subscribe (conn, BZ_NAME,
      "org.freedesktop.DBus.Properties", "PropertiesChanged", NULL, BZ_ADAPTER,
      G_DBUS_SIGNAL_FLAGS_NONE, on_props_changed, s, NULL);
  p->sub_device = g_dbus_connection_signal_subscribe (conn, BZ_NAME,
      "org.freedesktop.DBus.Properties", "PropertiesChanged", NULL, BZ_DEVICE,
      G_DBUS_SIGNAL_FLAGS_NONE, on_device_props_changed, s, NULL);
  p->sub_added = g_dbus_connection_signal_subscribe (conn, BZ_NAME,
      "org.freedesktop.DBus.ObjectManager", "InterfacesAdded", "/", NULL,
      G_DBUS_SIGNAL_FLAGS_NONE, on_objects_changed, s, NULL);
  p->sub_removed = g_dbus_connection_signal_subscribe (conn, BZ_NAME,
      "org.freedesktop.DBus.ObjectManager", "InterfacesRemoved", "/", NULL,
      G_DBUS_SIGNAL_FLAGS_NONE, on_objects_changed, s, NULL);
  scan_adapters (s);
}

static void
name_vanished (GDBusConnection *conn, const gchar *name, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  unsubscribe_all (p);
  g_clear_object (&p->conn);
  g_clear_pointer (&p->adapter, g_free);
  g_clear_pointer (&p->connected_detail, g_free);
  cc_service_set_detail (s, NULL);
  cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE, "The Bluetooth service (bluetoothd) is not running");
}

static void
set_done (gboolean ok, const GError *error, gpointer data)
{
  CcService *s = data;
  cc_service_set_busy (s, FALSE);
  if (!ok)
    {
      gchar *msg = cc_dbus_error_message (error);
      cc_service_set_error (s, msg);
      g_warning ("Bluetooth toggle failed: %s", msg);
      g_free (msg);
    }
  else
    scan_adapters (s);   /* confirm the real state */
}

static void
bt_toggle (CcService *s)
{
  Priv *p = s->priv;
  if (s->busy || s->availability != CC_AVAIL_AVAILABLE || !p->conn || !p->adapter)
    return;
  cc_service_set_error (s, NULL);
  cc_service_set_busy (s, TRUE);
  cc_dbus_set_property (p->conn, BZ_NAME, p->adapter, BZ_ADAPTER, "Powered",
                        g_variant_new_boolean (!s->enabled), p->cancel, set_done, s);
}

static void
bt_start (CcService *s)
{
  Priv *p = s->priv;
  p->watch_id = g_bus_watch_name (G_BUS_TYPE_SYSTEM, BZ_NAME,
                                  G_BUS_NAME_WATCHER_FLAGS_NONE,
                                  name_appeared, name_vanished, s, NULL);
}

static void
bt_finalize (CcService *s)
{
  Priv *p = s->priv;
  g_cancellable_cancel (p->cancel);
  unsubscribe_all (p);
  if (p->watch_id)
    g_bus_unwatch_name (p->watch_id);
  g_clear_object (&p->conn);
  g_free (p->adapter);
  g_free (p->connected_detail);
  g_object_unref (p->cancel);
  g_free (p);
}

CcService *
cc_bluetooth_service_new (void)
{
  CcService *s = g_new0 (CcService, 1);
  Priv *p = g_new0 (Priv, 1);
  p->cancel = g_cancellable_new ();
  s->priv = p;
  s->id = "bluetooth";
  s->label = "Bluetooth";
  s->icon_on = "bluetooth-active-symbolic";
  s->icon_off = "bluetooth-disabled-symbolic";
  s->start = bt_start;
  s->toggle = bt_toggle;
  s->finalize = bt_finalize;
  return s;
}
