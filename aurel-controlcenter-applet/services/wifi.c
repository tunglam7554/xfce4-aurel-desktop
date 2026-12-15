/* Wi-Fi radio via NetworkManager's D-Bus API (system bus).
 *   org.freedesktop.NetworkManager  /org/freedesktop/NetworkManager
 *   properties WirelessEnabled (rw), WirelessHardwareEnabled (ro)
 * State is event driven: name watch + PropertiesChanged. No polling. */
#include "services/services.h"
#include "services/dbus-util.h"

#define NM_NAME  "org.freedesktop.NetworkManager"
#define NM_PATH  "/org/freedesktop/NetworkManager"
#define NM_IFACE "org.freedesktop.NetworkManager"

typedef struct {
  GCancellable    *cancel;
  GDBusConnection *conn;
  guint            watch_id;
  guint            sub_id;
  guint            detail_generation;
  gboolean         wifi_on;
  gboolean         hw_on;
} Priv;

typedef struct {
  CcService    *service;
  GCancellable *cancel;
  gchar       **paths;
  guint         index;
  guint         generation;
} ActiveRequest;

static void active_request_next (ActiveRequest *request);

static void
active_request_free (ActiveRequest *request)
{
  g_object_unref (request->cancel);
  g_strfreev (request->paths);
  g_free (request);
}

static void
active_connection_done (GObject *src, GAsyncResult *res, gpointer data)
{
  ActiveRequest *request = data;
  GError *err = NULL;
  GVariant *ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &err);
  CcService *s;
  Priv *p;

  if (g_cancellable_is_cancelled (request->cancel))
    {
      g_clear_error (&err);
      g_clear_pointer (&ret, g_variant_unref);
      active_request_free (request);
      return;
    }

  s = request->service;
  p = s->priv;
  if (request->generation != p->detail_generation)
    goto next;

  if (ret)
    {
      GVariant *props = g_variant_get_child_value (ret, 0);
      const gchar *type = NULL;
      const gchar *id = NULL;

      g_variant_lookup (props, "Type", "&s", &type);
      g_variant_lookup (props, "Id", "&s", &id);
      if (g_strcmp0 (type, "802-11-wireless") == 0 && id && *id)
        {
          cc_service_set_detail (s, id);
          g_variant_unref (props);
          active_request_free (request);
          goto done;
        }
      g_variant_unref (props);
    }

next:
  request->index++;
  active_request_next (request);

done:
  g_clear_error (&err);
  g_clear_pointer (&ret, g_variant_unref);
}

static void
active_request_next (ActiveRequest *request)
{
  CcService *s;
  Priv *p;

  if (g_cancellable_is_cancelled (request->cancel))
    {
      active_request_free (request);
      return;
    }
  s = request->service;
  p = s->priv;
  if (request->generation != p->detail_generation)
    {
      active_request_free (request);
      return;
    }
  if (request->paths[request->index] == NULL)
    {
      cc_service_set_detail (s, NULL);
      active_request_free (request);
      return;
    }

  g_dbus_connection_call (p->conn, NM_NAME, request->paths[request->index],
                          "org.freedesktop.DBus.Properties", "GetAll",
                          g_variant_new ("(s)",
                            "org.freedesktop.NetworkManager.Connection.Active"),
                          G_VARIANT_TYPE ("(a{sv})"), G_DBUS_CALL_FLAGS_NONE, -1,
                          request->cancel, active_connection_done, request);
}

static void
refresh_active_connection (CcService *s, GVariant *dict)
{
  Priv *p = s->priv;
  GVariant *paths;
  ActiveRequest *request;

  p->detail_generation++;
  if (!p->wifi_on)
    {
      cc_service_set_detail (s, NULL);
      return;
    }

  paths = g_variant_lookup_value (dict, "ActiveConnections",
                                  G_VARIANT_TYPE ("ao"));
  if (paths == NULL)
    return;

  request = g_new0 (ActiveRequest, 1);
  request->service = s;
  request->cancel = g_object_ref (p->cancel);
  request->paths = g_variant_dup_objv (paths, NULL);
  request->generation = p->detail_generation;
  g_variant_unref (paths);
  active_request_next (request);
}

static void
apply (CcService *s)
{
  Priv *p = s->priv;
  if (!p->hw_on)
    {
      p->detail_generation++;
      cc_service_set_detail (s, NULL);
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE,
                         "Wi-Fi is turned off by a hardware switch");
    }
  else
    {
      if (!p->wifi_on)
        {
          p->detail_generation++;
          cc_service_set_detail (s, NULL);
        }
      cc_service_update (s, CC_AVAIL_AVAILABLE, p->wifi_on, NULL);
    }
}

static void
read_props (CcService *s, GVariant *dict)
{
  Priv *p = s->priv;
  gboolean b;
  if (g_variant_lookup (dict, "WirelessEnabled", "b", &b))
    p->wifi_on = b;
  if (g_variant_lookup (dict, "WirelessHardwareEnabled", "b", &b))
    p->hw_on = b;
}

static void
on_props_changed (GDBusConnection *c, const gchar *sender, const gchar *path,
                  const gchar *iface, const gchar *signal, GVariant *params,
                  gpointer data)
{
  CcService *s = data;
  GVariant *changed = g_variant_get_child_value (params, 1);
  GVariant *active;
  read_props (s, changed);
  active = g_variant_lookup_value (changed, "ActiveConnections",
                                   G_VARIANT_TYPE ("ao"));
  if (active)
    {
      refresh_active_connection (s, changed);
      g_variant_unref (active);
    }
  g_variant_unref (changed);
  apply (s);
}

static void
get_all_done (GObject *src, GAsyncResult *res, gpointer data)
{
  GError *err = NULL;
  GVariant *ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &err);

  if (err && g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    {
      g_error_free (err);
      return;
    }
  CcService *s = data;
  if (ret)
    {
      GVariant *dict = g_variant_get_child_value (ret, 0);
      read_props (s, dict);
      refresh_active_connection (s, dict);
      g_variant_unref (dict);
      g_variant_unref (ret);
      apply (s);
    }
  else
    {
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE, "Cannot read NetworkManager state");
      g_clear_error (&err);
    }
}

static void
refresh (CcService *s)
{
  Priv *p = s->priv;
  g_dbus_connection_call (p->conn, NM_NAME, NM_PATH, "org.freedesktop.DBus.Properties",
                          "GetAll", g_variant_new ("(s)", NM_IFACE),
                          G_VARIANT_TYPE ("(a{sv})"), G_DBUS_CALL_FLAGS_NONE, -1,
                          p->cancel, get_all_done, s);
}

static void
name_appeared (GDBusConnection *conn, const gchar *name, const gchar *owner, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  g_clear_object (&p->conn);
  p->conn = g_object_ref (conn);
  p->hw_on = TRUE;
  if (p->sub_id)
    g_dbus_connection_signal_unsubscribe (conn, p->sub_id);
  p->sub_id = g_dbus_connection_signal_subscribe (conn, NM_NAME,
      "org.freedesktop.DBus.Properties", "PropertiesChanged", NM_PATH, NM_IFACE,
      G_DBUS_SIGNAL_FLAGS_NONE, on_props_changed, s, NULL);
  refresh (s);
}

static void
name_vanished (GDBusConnection *conn, const gchar *name, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  if (p->sub_id && p->conn)
    g_dbus_connection_signal_unsubscribe (p->conn, p->sub_id);
  p->sub_id = 0;
  g_clear_object (&p->conn);
  p->detail_generation++;
  cc_service_set_detail (s, NULL);
  cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE, "NetworkManager is not running");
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
      g_warning ("Wi-Fi toggle failed: %s", msg);
      g_free (msg);
    }
  else if (((Priv *) s->priv)->conn)
    refresh (s);   /* make sure we show the real state */
}

static void
wifi_toggle (CcService *s)
{
  Priv *p = s->priv;
  if (s->busy || s->availability != CC_AVAIL_AVAILABLE || !p->conn)
    return;
  cc_service_set_error (s, NULL);
  cc_service_set_busy (s, TRUE);
  cc_dbus_set_property (p->conn, NM_NAME, NM_PATH, NM_IFACE, "WirelessEnabled",
                        g_variant_new_boolean (!s->enabled), p->cancel, set_done, s);
}

static void
wifi_start (CcService *s)
{
  Priv *p = s->priv;
  p->watch_id = g_bus_watch_name (G_BUS_TYPE_SYSTEM, NM_NAME,
                                  G_BUS_NAME_WATCHER_FLAGS_NONE,
                                  name_appeared, name_vanished, s, NULL);
}

static void
wifi_finalize (CcService *s)
{
  Priv *p = s->priv;
  g_cancellable_cancel (p->cancel);
  if (p->sub_id && p->conn)
    g_dbus_connection_signal_unsubscribe (p->conn, p->sub_id);
  if (p->watch_id)
    g_bus_unwatch_name (p->watch_id);
  g_clear_object (&p->conn);
  g_object_unref (p->cancel);
  g_free (p);
}

CcService *
cc_wifi_service_new (void)
{
  CcService *s = g_new0 (CcService, 1);
  Priv *p = g_new0 (Priv, 1);
  p->cancel = g_cancellable_new ();
  s->priv = p;
  s->id = "wifi";
  s->label = "Wi-Fi";
  s->icon_on = "network-wireless-symbolic";
  s->icon_off = "network-wireless-offline-symbolic";
  s->start = wifi_start;
  s->toggle = wifi_toggle;
  s->finalize = wifi_finalize;
  return s;
}
