/* VPN quick toggle through NetworkManager's saved connection profiles. */
#include "services/services.h"
#include "services/dbus-util.h"

#define NM_NAME "org.freedesktop.NetworkManager"
#define NM_PATH "/org/freedesktop/NetworkManager"
#define NM_IFACE "org.freedesktop.NetworkManager"
#define NM_SETTINGS_PATH "/org/freedesktop/NetworkManager/Settings"
#define NM_SETTINGS_IFACE "org.freedesktop.NetworkManager.Settings"
#define NM_CONN_IFACE "org.freedesktop.NetworkManager.Settings.Connection"
#define NM_ACTIVE_IFACE "org.freedesktop.NetworkManager.Connection.Active"

typedef struct { gchar *path; gchar *id; } VpnProfile;
typedef struct {
  GCancellable *cancel;
  GDBusConnection *conn;
  guint watch_id, signal_id;
  GPtrArray *profiles;
  gchar *active_path, *active_id;
  guint profile_generation, active_generation;
} Priv;
typedef struct { CcService *service; gchar **paths; guint index, generation; } PathRequest;

static void
profile_free (gpointer data)
{
  VpnProfile *profile = data;
  g_free (profile->path); g_free (profile->id); g_free (profile);
}

static void
update_service (CcService *s)
{
  Priv *p = s->priv;
  if (p->active_path != NULL)
    {
      cc_service_update (s, CC_AVAIL_AVAILABLE, TRUE, NULL);
      cc_service_set_detail (s, p->active_id ? p->active_id : "Connected");
    }
  else if (p->profiles->len > 0)
    {
      VpnProfile *profile = g_ptr_array_index (p->profiles, 0);
      cc_service_update (s, CC_AVAIL_AVAILABLE, FALSE, NULL);
      cc_service_set_detail (s, profile->id);
    }
  else
    {
      cc_service_set_detail (s, NULL);
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE,
                         "No NetworkManager VPN profiles are configured");
    }
}

static void
profile_next (PathRequest *request);

static void
profile_request_free (PathRequest *request)
{
  g_strfreev (request->paths);
  g_free (request);
}

static void
profile_settings_done (GObject *src, GAsyncResult *res, gpointer data)
{
  PathRequest *request = data;
  CcService *s = request->service;
  Priv *p = s->priv;
  GError *error = NULL;
  GVariant *ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &error);
  if (error && g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    { g_error_free (error); profile_request_free (request); return; }
  if (request->generation != p->profile_generation)
    goto next;
  if (ret)
    {
      GVariant *settings = g_variant_get_child_value (ret, 0);
      GVariant *connection = g_variant_lookup_value (settings, "connection", G_VARIANT_TYPE_VARDICT);
      const gchar *type = NULL, *id = NULL;
      if (connection)
        {
          g_variant_lookup (connection, "type", "&s", &type);
          g_variant_lookup (connection, "id", "&s", &id);
          if (g_strcmp0 (type, "vpn") == 0 && id)
            {
              VpnProfile *profile = g_new0 (VpnProfile, 1);
              profile->path = g_strdup (request->paths[request->index]);
              profile->id = g_strdup (id);
              g_ptr_array_add (p->profiles, profile);
            }
          g_variant_unref (connection);
        }
      g_variant_unref (settings);
      g_variant_unref (ret);
    }
next:
  g_clear_error (&error);
  request->index++;
  profile_next (request);
}

static void
profile_next (PathRequest *request)
{
  CcService *s = request->service;
  Priv *p = s->priv;
  if (g_cancellable_is_cancelled (p->cancel) ||
      request->generation != p->profile_generation ||
      request->paths[request->index] == NULL)
    {
      if (request->generation == p->profile_generation) update_service (s);
      profile_request_free (request);
      return;
    }
  g_dbus_connection_call (p->conn, NM_NAME, request->paths[request->index],
      NM_CONN_IFACE, "GetSettings", NULL, G_VARIANT_TYPE ("(a{sa{sv}})"),
      G_DBUS_CALL_FLAGS_NONE, -1, p->cancel, profile_settings_done, request);
}

static void
profiles_list_done (GObject *src, GAsyncResult *res, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  GError *error = NULL;
  GVariant *ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &error);
  if (error && g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    { g_error_free (error); return; }
  p->profile_generation++;
  g_ptr_array_set_size (p->profiles, 0);
  if (ret)
    {
      GVariant *paths = g_variant_get_child_value (ret, 0);
      PathRequest *request = g_new0 (PathRequest, 1);
      request->service = s;
      request->paths = g_variant_dup_objv (paths, NULL);
      request->generation = p->profile_generation;
      g_variant_unref (paths); g_variant_unref (ret);
      profile_next (request);
    }
  else
    {
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE,
                         "Cannot list NetworkManager connections");
      g_clear_error (&error);
    }
}

static void
refresh_profiles (CcService *s)
{
  Priv *p = s->priv;
  g_dbus_connection_call (p->conn, NM_NAME, NM_SETTINGS_PATH, NM_SETTINGS_IFACE,
      "ListConnections", NULL, G_VARIANT_TYPE ("(ao)"), G_DBUS_CALL_FLAGS_NONE,
      -1, p->cancel, profiles_list_done, s);
}

static void active_next (PathRequest *request);
static void
active_request_free (PathRequest *request)
{
  g_strfreev (request->paths); g_free (request);
}

static void
active_connection_done (GObject *src, GAsyncResult *res, gpointer data)
{
  PathRequest *request = data;
  CcService *s = request->service;
  Priv *p = s->priv;
  GError *error = NULL;
  GVariant *ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &error);
  if (error && g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    { g_error_free (error); active_request_free (request); return; }
  if (request->generation != p->active_generation)
    goto next;
  if (ret)
    {
      GVariant *dict = g_variant_get_child_value (ret, 0);
      gboolean vpn = FALSE;
      const gchar *id = NULL;
      g_variant_lookup (dict, "Vpn", "b", &vpn);
      g_variant_lookup (dict, "Id", "&s", &id);
      if (vpn)
        {
          g_free (p->active_path); p->active_path = g_strdup (request->paths[request->index]);
          g_free (p->active_id); p->active_id = g_strdup (id ? id : "VPN");
          g_variant_unref (dict); g_variant_unref (ret);
          cc_service_set_busy (s, FALSE);
          update_service (s);
          active_request_free (request);
          return;
        }
      g_variant_unref (dict); g_variant_unref (ret);
    }
next:
  g_clear_error (&error);
  request->index++;
  active_next (request);
}

static void
active_next (PathRequest *request)
{
  CcService *s = request->service;
  Priv *p = s->priv;
  if (g_cancellable_is_cancelled (p->cancel) ||
      request->generation != p->active_generation ||
      request->paths[request->index] == NULL)
    {
      if (request->generation == p->active_generation)
        {
          g_clear_pointer (&p->active_path, g_free);
          g_clear_pointer (&p->active_id, g_free);
          cc_service_set_busy (s, FALSE);
          update_service (s);
        }
      active_request_free (request);
      return;
    }
  g_dbus_connection_call (p->conn, NM_NAME, request->paths[request->index],
      "org.freedesktop.DBus.Properties", "GetAll", g_variant_new ("(s)", NM_ACTIVE_IFACE),
      G_VARIANT_TYPE ("(a{sv})"), G_DBUS_CALL_FLAGS_NONE, -1, p->cancel,
      active_connection_done, request);
}

static void
refresh_active_done (GObject *src, GAsyncResult *res, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  GError *error = NULL;
  GVariant *ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &error);
  if (error && g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    { g_error_free (error); return; }
  p->active_generation++;
  if (ret)
    {
      GVariant *dict = g_variant_get_child_value (ret, 0);
      GVariant *paths = g_variant_lookup_value (dict, "ActiveConnections", G_VARIANT_TYPE ("ao"));
      PathRequest *request = g_new0 (PathRequest, 1);
      request->service = s;
      request->paths = paths ? g_variant_dup_objv (paths, NULL) : g_new0 (gchar *, 1);
      request->generation = p->active_generation;
      g_clear_pointer (&paths, g_variant_unref);
      g_variant_unref (dict); g_variant_unref (ret);
      active_next (request);
    }
  else
    {
      cc_service_set_busy (s, FALSE);
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE,
                         "Cannot read active NetworkManager connections");
      g_clear_error (&error);
    }
}

static void
refresh_active (CcService *s)
{
  Priv *p = s->priv;
  g_dbus_connection_call (p->conn, NM_NAME, NM_PATH,
      "org.freedesktop.DBus.Properties", "GetAll", g_variant_new ("(s)", NM_IFACE),
      G_VARIANT_TYPE ("(a{sv})"), G_DBUS_CALL_FLAGS_NONE, -1, p->cancel,
      refresh_active_done, s);
}

static void
on_props_changed (GDBusConnection *conn, const gchar *sender, const gchar *path,
                  const gchar *iface, const gchar *signal, GVariant *params, gpointer data)
{
  CcService *s = data;
  GVariant *changed = g_variant_get_child_value (params, 1);
  GVariant *active = g_variant_lookup_value (changed, "ActiveConnections",
                                             G_VARIANT_TYPE ("ao"));
  if (active)
    { refresh_active (s); g_variant_unref (active); }
  g_variant_unref (changed);
}

static void
action_done (GObject *src, GAsyncResult *res, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  GError *error = NULL;
  GVariant *ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &error);
  if (ret) g_variant_unref (ret);
  if (error)
    {
      cc_service_set_busy (s, FALSE);
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        {
          gchar *message = cc_dbus_error_message (error);
          cc_service_set_error (s, message);
          g_warning ("VPN toggle failed: %s", message); g_free (message);
        }
      g_error_free (error);
    }
  else if (p->conn)
    refresh_active (s);
  else
    cc_service_set_busy (s, FALSE);
}

static void
vpn_toggle (CcService *s)
{
  Priv *p = s->priv;
  if (!p->conn || s->busy) return;
  cc_service_set_error (s, NULL);
  cc_service_set_busy (s, TRUE);
  if (p->active_path)
    g_dbus_connection_call (p->conn, NM_NAME, NM_PATH, NM_IFACE,
        "DeactivateConnection", g_variant_new ("(o)", p->active_path), NULL,
        G_DBUS_CALL_FLAGS_NONE, 30000, p->cancel, action_done, s);
  else if (p->profiles->len > 0)
    {
      VpnProfile *profile = g_ptr_array_index (p->profiles, 0);
      g_dbus_connection_call (p->conn, NM_NAME, NM_PATH, NM_IFACE,
          "ActivateConnection", g_variant_new ("(ooo)", profile->path, "/", "/"),
          G_VARIANT_TYPE ("(o)"), G_DBUS_CALL_FLAGS_NONE, 60000, p->cancel,
          action_done, s);
    }
}

static void
name_appeared (GDBusConnection *conn, const gchar *name, const gchar *owner, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  g_set_object (&p->conn, conn);
  p->signal_id = g_dbus_connection_signal_subscribe (p->conn, NM_NAME,
      "org.freedesktop.DBus.Properties", "PropertiesChanged", NM_PATH, NM_IFACE,
      G_DBUS_SIGNAL_FLAGS_NONE, on_props_changed, s, NULL);
  refresh_profiles (s);
  refresh_active (s);
}

static void
name_vanished (GDBusConnection *conn, const gchar *name, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  if (p->signal_id && p->conn) g_dbus_connection_signal_unsubscribe (p->conn, p->signal_id);
  p->signal_id = 0;
  g_clear_object (&p->conn);
  p->profile_generation++; p->active_generation++;
  g_ptr_array_set_size (p->profiles, 0);
  g_clear_pointer (&p->active_path, g_free); g_clear_pointer (&p->active_id, g_free);
  cc_service_set_busy (s, FALSE);
  cc_service_set_detail (s, NULL);
  cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE, "NetworkManager is not running");
}

static void start (CcService *s)
{
  Priv *p = s->priv;
  p->watch_id = g_bus_watch_name (G_BUS_TYPE_SYSTEM, NM_NAME,
      G_BUS_NAME_WATCHER_FLAGS_NONE, name_appeared, name_vanished, s, NULL);
}

static void finalize (CcService *s)
{
  Priv *p = s->priv;
  g_cancellable_cancel (p->cancel);
  if (p->signal_id && p->conn) g_dbus_connection_signal_unsubscribe (p->conn, p->signal_id);
  if (p->watch_id) g_bus_unwatch_name (p->watch_id);
  g_clear_object (&p->conn); g_object_unref (p->cancel);
  g_ptr_array_unref (p->profiles);
  g_free (p->active_path); g_free (p->active_id); g_free (p);
}

CcService *cc_vpn_service_new (void)
{
  CcService *s = g_new0 (CcService, 1);
  Priv *p = g_new0 (Priv, 1);
  p->cancel = g_cancellable_new ();
  p->profiles = g_ptr_array_new_with_free_func (profile_free);
  s->priv = p;
  s->id = "vpn"; s->label = "VPN";
  s->icon_on = "network-vpn-symbolic"; s->icon_off = "network-vpn-symbolic";
  s->start = start; s->toggle = vpn_toggle; s->finalize = finalize;
  return s;
}
