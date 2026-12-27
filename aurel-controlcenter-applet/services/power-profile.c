/* Power profile selection through power-profiles-daemon's system D-Bus API. */
#include "services/services.h"
#include "services/dbus-util.h"

#define PPD_NAME  "org.freedesktop.UPower.PowerProfiles"
#define PPD_PATH  "/org/freedesktop/UPower/PowerProfiles"
#define PPD_IFACE "org.freedesktop.UPower.PowerProfiles"

typedef struct {
  gchar *name;
  gchar *label;
} Profile;

typedef struct {
  GCancellable *cancel;
  GDBusConnection *conn;
  guint watch_id;
  guint signal_id;
  GPtrArray *profiles;
  gchar *active;
} Priv;

static void
profile_free (gpointer data)
{
  Profile *profile = data;
  g_free (profile->name);
  g_free (profile->label);
  g_free (profile);
}

static gchar *
profile_label (const gchar *name)
{
  if (g_strcmp0 (name, "power-saver") == 0) return g_strdup ("Power Saver");
  if (g_strcmp0 (name, "balanced") == 0) return g_strdup ("Balanced");
  if (g_strcmp0 (name, "performance") == 0) return g_strdup ("Performance");
  return g_strdup (name);
}

static void
update_service (CcService *s)
{
  Priv *p = s->priv;
  Profile *active_profile = NULL;
  for (guint i = 0; i < p->profiles->len; i++)
    {
      Profile *profile = g_ptr_array_index (p->profiles, i);
      if (g_strcmp0 (profile->name, p->active) == 0)
        active_profile = profile;
    }
  if (active_profile == NULL)
    {
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE,
                         "No power profiles are available");
      return;
    }
  cc_service_update (s, CC_AVAIL_AVAILABLE,
                     g_strcmp0 (p->active, "balanced") != 0, NULL);
  cc_service_set_detail (s, active_profile->label);
}

static void
read_all_done (GObject *src, GAsyncResult *res, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  GError *err = NULL;
  GVariant *ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &err);
  if (err && g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    { g_error_free (err); return; }
  if (ret)
    {
      GVariant *dict = g_variant_get_child_value (ret, 0);
      const gchar *active = NULL;
      GVariant *profiles = g_variant_lookup_value (dict, "Profiles", G_VARIANT_TYPE ("aa{sv}"));
      g_variant_lookup (dict, "ActiveProfile", "&s", &active);
      g_free (p->active);
      p->active = g_strdup (active);
      g_ptr_array_set_size (p->profiles, 0);
      if (profiles)
        {
          GVariantIter iter;
          GVariant *entry;
          g_variant_iter_init (&iter, profiles);
          while ((entry = g_variant_iter_next_value (&iter)) != NULL)
            {
              const gchar *name = NULL;
              g_variant_lookup (entry, "Profile", "&s", &name);
              if (name)
                {
                  Profile *profile = g_new0 (Profile, 1);
                  profile->name = g_strdup (name);
                  profile->label = profile_label (name);
                  g_ptr_array_add (p->profiles, profile);
                }
              g_variant_unref (entry);
            }
          g_variant_unref (profiles);
        }
      update_service (s);
      g_variant_unref (dict);
      g_variant_unref (ret);
    }
  else
    {
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE,
                         "Cannot read power profiles");
      g_clear_error (&err);
    }
}

static void
refresh (CcService *s)
{
  Priv *p = s->priv;
  g_dbus_connection_call (p->conn, PPD_NAME, PPD_PATH,
      "org.freedesktop.DBus.Properties", "GetAll", g_variant_new ("(s)", PPD_IFACE),
      G_VARIANT_TYPE ("(a{sv})"), G_DBUS_CALL_FLAGS_NONE, -1, p->cancel,
      read_all_done, s);
}

static void
on_properties_changed (GDBusConnection *conn, const gchar *sender,
                       const gchar *path, const gchar *iface,
                       const gchar *signal, GVariant *params, gpointer data)
{
  refresh (data);
}

static void
name_appeared (GDBusConnection *conn, const gchar *name, const gchar *owner,
               gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  g_set_object (&p->conn, conn);
  p->signal_id = g_dbus_connection_signal_subscribe (p->conn, PPD_NAME,
      "org.freedesktop.DBus.Properties", "PropertiesChanged", PPD_PATH,
      PPD_IFACE, G_DBUS_SIGNAL_FLAGS_NONE, on_properties_changed, s, NULL);
  refresh (s);
}

static void
name_vanished (GDBusConnection *conn, const gchar *name, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  if (p->signal_id && p->conn)
    g_dbus_connection_signal_unsubscribe (p->conn, p->signal_id);
  p->signal_id = 0;
  g_clear_object (&p->conn);
  cc_service_set_detail (s, NULL);
  cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE,
                     "Power Profiles daemon is not running");
}

static void
set_done (gboolean ok, const GError *error, gpointer data)
{
  CcService *s = data;
  cc_service_set_busy (s, FALSE);
  if (!ok)
    {
      gchar *message = cc_dbus_error_message (error);
      cc_service_set_error (s, message);
      g_warning ("Power Profile change failed: %s", message);
      g_free (message);
    }
  else if (((Priv *) s->priv)->conn)
    refresh (s);
}

static void
power_profile_toggle (CcService *s)
{
  Priv *p = s->priv;
  if (p->conn == NULL || s->busy || p->profiles->len == 0)
    return;
  guint current = 0;
  for (guint i = 0; i < p->profiles->len; i++)
    if (g_strcmp0 (((Profile *) g_ptr_array_index (p->profiles, i))->name, p->active) == 0)
      current = i;
  Profile *next = g_ptr_array_index (p->profiles, (current + 1) % p->profiles->len);
  cc_service_set_error (s, NULL);
  cc_service_set_busy (s, TRUE);
  cc_dbus_set_property (p->conn, PPD_NAME, PPD_PATH, PPD_IFACE,
                        "ActiveProfile", g_variant_new_string (next->name),
                        p->cancel, set_done, s);
}

static void
start (CcService *s)
{
  Priv *p = s->priv;
  p->watch_id = g_bus_watch_name (G_BUS_TYPE_SYSTEM, PPD_NAME,
      G_BUS_NAME_WATCHER_FLAGS_NONE, name_appeared, name_vanished, s, NULL);
}

static void
finalize (CcService *s)
{
  Priv *p = s->priv;
  g_cancellable_cancel (p->cancel);
  if (p->signal_id && p->conn)
    g_dbus_connection_signal_unsubscribe (p->conn, p->signal_id);
  if (p->watch_id) g_bus_unwatch_name (p->watch_id);
  g_clear_object (&p->conn);
  g_object_unref (p->cancel);
  g_ptr_array_unref (p->profiles);
  g_free (p->active);
  g_free (p);
}

CcService *
cc_power_profile_service_new (void)
{
  CcService *s = g_new0 (CcService, 1);
  Priv *p = g_new0 (Priv, 1);
  p->cancel = g_cancellable_new ();
  p->profiles = g_ptr_array_new_with_free_func (profile_free);
  s->priv = p;
  s->id = "power-profile";
  s->label = "Power Profile";
  s->icon_on = "power-profile-power-saver-symbolic";
  s->icon_off = "power-profile-balanced-symbolic";
  s->start = start;
  s->toggle = power_profile_toggle;
  s->finalize = finalize;
  return s;
}
