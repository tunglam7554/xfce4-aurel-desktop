#include "bt-client.h"
#include "../core/bt-constants.h"
#include "../core/bt-log.h"

#include <string.h>

#define BLUEZ_SERVICE   "org.bluez"
#define IFACE_ADAPTER   "org.bluez.Adapter1"
#define IFACE_DEVICE    "org.bluez.Device1"
#define IFACE_PROPS     "org.freedesktop.DBus.Properties"

enum {
  SIGNAL_ADAPTER_CHANGED,
  SIGNAL_DEVICE_ADDED,
  SIGNAL_DEVICE_CHANGED,
  SIGNAL_DEVICE_REMOVED,
  SIGNAL_ERROR,
  N_SIGNALS
};
static guint signals[N_SIGNALS];

struct _BtClient
{
  GObject             parent_instance;

  guint               name_watch;
  GDBusObjectManager *manager;
  GCancellable       *manager_cancellable;   /* manager construction only */
  GCancellable       *cancellable;           /* every method call; cancelled on shutdown */
  gboolean            shut_down;

  BtAvailability      availability;
  gchar              *adapter_path;
  GHashTable         *devices;               /* path -> BtDevice* */

  gboolean            power_busy;
  gboolean            discovery_busy;
  gboolean            discovery_ours;        /* we hold a StartDiscovery session */
  guint               scan_timeout;
};

G_DEFINE_TYPE (BtClient, bt_client, G_TYPE_OBJECT)

/* ------------------------------------------------------------------ helpers */

static void
bt_device_free (BtDevice *d)
{
  g_free (d->path);
  g_free (d->address);
  g_free (d->name);
  g_free (d->icon);
  g_free (d->error);
  g_free (d);
}

static gchar *
prop_string (GDBusProxy *p, const gchar *name)
{
  GVariant *v = g_dbus_proxy_get_cached_property (p, name);
  gchar *s = NULL;
  if (v != NULL)
    {
      if (g_variant_is_of_type (v, G_VARIANT_TYPE_STRING) ||
          g_variant_is_of_type (v, G_VARIANT_TYPE_OBJECT_PATH))
        s = g_variant_dup_string (v, NULL);
      g_variant_unref (v);
    }
  return s;
}

static gboolean
prop_bool (GDBusProxy *p, const gchar *name)
{
  GVariant *v = g_dbus_proxy_get_cached_property (p, name);
  gboolean b = FALSE;
  if (v != NULL)
    {
      if (g_variant_is_of_type (v, G_VARIANT_TYPE_BOOLEAN))
        b = g_variant_get_boolean (v);
      g_variant_unref (v);
    }
  return b;
}

/* Returns a new reference or NULL. */
static GDBusProxy *
get_iface (BtClient *self, const gchar *path, const gchar *iface)
{
  GDBusInterface *i;

  if (self->manager == NULL || path == NULL)
    return NULL;
  i = g_dbus_object_manager_get_interface (self->manager, path, iface);
  return i != NULL ? G_DBUS_PROXY (i) : NULL;
}

static GDBusProxy *
get_adapter (BtClient *self)
{
  return get_iface (self, self->adapter_path, IFACE_ADAPTER);
}

static void
emit_adapter_changed (BtClient *self)
{
  g_signal_emit (self, signals[SIGNAL_ADAPTER_CHANGED], 0);
}

static void
emit_error (BtClient *self, const gchar *message)
{
  g_signal_emit (self, signals[SIGNAL_ERROR], 0, message);
}

/* Turns a D-Bus error into something a user can read. */
static gchar *
describe_error (const GError *error)
{
  gchar  *remote = g_dbus_error_get_remote_error (error);
  GError *copy = g_error_copy (error);
  gchar  *result;

  g_dbus_error_strip_remote_error (copy);

  if (remote == NULL)
    result = g_strdup (copy->message);
  else if (g_str_has_suffix (remote, "Error.InProgress"))
    result = g_strdup (_("Operation already in progress"));
  else if (g_str_has_suffix (remote, "Error.NotReady"))
    result = g_strdup (_("Bluetooth adapter is not ready"));
  else if (g_str_has_suffix (remote, "Error.AuthenticationFailed"))
    result = g_strdup (_("Authentication failed"));
  else if (g_str_has_suffix (remote, "Error.AuthenticationCanceled"))
    result = g_strdup (_("Authentication canceled"));
  else if (g_str_has_suffix (remote, "Error.AuthenticationRejected"))
    result = g_strdup (_("Authentication rejected"));
  else if (g_str_has_suffix (remote, "Error.AuthenticationTimeout"))
    result = g_strdup (_("Authentication timed out"));
  else if (g_str_has_suffix (remote, "Error.AlreadyConnected"))
    result = g_strdup (_("Already connected"));
  else if (g_str_has_suffix (remote, "Error.NotAuthorized") ||
           g_str_has_suffix (remote, "Error.NotPermitted") ||
           g_str_has_suffix (remote, "Error.AccessDenied"))
    result = g_strdup (_("Permission denied"));
  else if (g_str_has_suffix (remote, "Error.ServiceUnknown") ||
           g_str_has_suffix (remote, "Error.NameHasNoOwner"))
    result = g_strdup (_("Bluetooth service unavailable"));
  else if (strstr (copy->message, "rfkill") != NULL)
    result = g_strdup (_("Bluetooth is blocked (rfkill)"));
  else
    result = g_strdup (copy->message);

  g_free (remote);
  g_error_free (copy);
  return result;
}

static void
report_error (BtClient *self, const GError *error, const gchar *prefix)
{
  gchar *what = describe_error (error);
  gchar *msg = g_strdup_printf ("%s: %s", prefix, what);
  bt_warn ("%s", msg);
  emit_error (self, what);
  g_free (what);
  g_free (msg);
}

/* ------------------------------------------------------------------ devices */

static void
device_refresh (BtDevice *d, GDBusProxy *p)
{
  GVariant *v;
  gchar *real_name;

  g_free (d->address);
  d->address = prop_string (p, "Address");

  real_name = prop_string (p, "Name");
  d->has_name = real_name != NULL;
  g_free (real_name);

  g_free (d->name);
  d->name = prop_string (p, "Alias");
  if (d->name == NULL)
    d->name = g_strdup (d->address != NULL ? d->address : "");

  g_free (d->icon);
  d->icon = prop_string (p, "Icon");

  d->paired = prop_bool (p, "Paired");
  d->trusted = prop_bool (p, "Trusted");
  d->connected = prop_bool (p, "Connected");

  v = g_dbus_proxy_get_cached_property (p, "RSSI");
  d->has_rssi = (v != NULL && g_variant_is_of_type (v, G_VARIANT_TYPE_INT16));
  d->rssi = d->has_rssi ? g_variant_get_int16 (v) : 0;
  if (v != NULL)
    g_variant_unref (v);
}

static void
device_emit_changed (BtClient *self, BtDevice *d)
{
  g_signal_emit (self, signals[SIGNAL_DEVICE_CHANGED], 0, d);
}

static void
device_set_op (BtClient *self, BtDevice *d, BtDeviceOp op, const gchar *error)
{
  d->op = op;
  g_free (d->error);
  d->error = g_strdup (error);
  device_emit_changed (self, d);
}

static gboolean
adapter_owns_device (BtClient *self, GDBusProxy *dev)
{
  gchar *a = prop_string (dev, "Adapter");
  gboolean ok = (a != NULL && g_strcmp0 (a, self->adapter_path) == 0);
  g_free (a);
  return ok;
}

static void
clear_scan_timeout (BtClient *self)
{
  if (self->scan_timeout != 0)
    {
      g_source_remove (self->scan_timeout);
      self->scan_timeout = 0;
    }
}

/* Re-derives adapter choice and the device set from the object manager. */
static void
bt_client_resync (BtClient *self)
{
  GList       *objects, *l, *keys;
  gchar       *best = NULL;
  gboolean     current_ok = FALSE;
  gboolean     adapter_changed = FALSE;
  GHashTable  *seen;
  BtAvailability old_av = self->availability;

  if (self->manager == NULL)
    return;

  objects = g_dbus_object_manager_get_objects (self->manager);

  /* 1. adapter: keep the current one while it exists, otherwise the lowest path (hci0) */
  for (l = objects; l != NULL; l = l->next)
    {
      GDBusObject *o = l->data;
      const gchar *op = g_dbus_object_get_object_path (o);
      GDBusInterface *i = g_dbus_object_get_interface (o, IFACE_ADAPTER);

      if (i == NULL)
        continue;
      g_object_unref (i);

      if (g_strcmp0 (op, self->adapter_path) == 0)
        current_ok = TRUE;
      if (best == NULL || strcmp (op, best) < 0)
        {
          g_free (best);
          best = g_strdup (op);
        }
    }

  if (!current_ok)
    {
      if (g_strcmp0 (self->adapter_path, best) != 0)
        {
          bt_debug ("adapter changed: %s -> %s",
                    self->adapter_path ? self->adapter_path : "(none)",
                    best ? best : "(none)");
          g_free (self->adapter_path);
          self->adapter_path = best;
          best = NULL;
          adapter_changed = TRUE;
          self->discovery_ours = FALSE;
          self->discovery_busy = FALSE;
          self->power_busy = FALSE;
          clear_scan_timeout (self);
        }
    }
  g_free (best);

  self->availability = self->adapter_path != NULL ? BT_AVAILABILITY_READY
                                                  : BT_AVAILABILITY_NO_ADAPTER;

  /* 2. devices that belong to this adapter */
  seen = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
  for (l = objects; l != NULL; l = l->next)
    {
      GDBusObject *o = l->data;
      const gchar *op = g_dbus_object_get_object_path (o);
      GDBusInterface *i = g_dbus_object_get_interface (o, IFACE_DEVICE);
      GDBusProxy *p;
      BtDevice *d;

      if (i == NULL)
        continue;
      p = G_DBUS_PROXY (i);

      if (self->adapter_path != NULL && adapter_owns_device (self, p))
        {
          g_hash_table_add (seen, g_strdup (op));
          d = g_hash_table_lookup (self->devices, op);
          if (d == NULL)
            {
              d = g_new0 (BtDevice, 1);
              d->path = g_strdup (op);
              device_refresh (d, p);
              g_hash_table_insert (self->devices, d->path, d);
              g_signal_emit (self, signals[SIGNAL_DEVICE_ADDED], 0, d);
            }
        }
      g_object_unref (i);
    }

  keys = g_hash_table_get_keys (self->devices);
  for (l = keys; l != NULL; l = l->next)
    {
      const gchar *path = l->data;
      if (!g_hash_table_contains (seen, path))
        {
          g_signal_emit (self, signals[SIGNAL_DEVICE_REMOVED], 0, path);
          g_hash_table_remove (self->devices, path);
        }
    }
  g_list_free (keys);
  g_hash_table_unref (seen);
  g_list_free_full (objects, g_object_unref);

  if (adapter_changed || old_av != self->availability)
    emit_adapter_changed (self);
}

/* ------------------------------------------------------------ manager events */

static void
on_object_added_removed (GDBusObjectManager *m, GDBusObject *o, gpointer data)
{
  bt_client_resync (data);
}

static void
on_interface_added_removed (GDBusObjectManager *m, GDBusObject *o,
                            GDBusInterface *i, gpointer data)
{
  bt_client_resync (data);
}

static void
on_props_changed (GDBusObjectManagerClient *m, GDBusObjectProxy *op,
                  GDBusProxy *ip, GVariant *changed,
                  const gchar *const *invalidated, gpointer data)
{
  BtClient *self = data;
  const gchar *iface = g_dbus_proxy_get_interface_name (ip);
  const gchar *path = g_dbus_proxy_get_object_path (ip);

  if (g_strcmp0 (iface, IFACE_ADAPTER) == 0)
    {
      if (g_strcmp0 (path, self->adapter_path) != 0)
        return;

      /* Our session cannot outlive Discovering=false / Powered=false. */
      if (!prop_bool (ip, "Discovering") || !prop_bool (ip, "Powered"))
        {
          self->discovery_ours = FALSE;
          clear_scan_timeout (self);
        }
      emit_adapter_changed (self);
    }
  else if (g_strcmp0 (iface, IFACE_DEVICE) == 0)
    {
      BtDevice *d = g_hash_table_lookup (self->devices, path);
      if (d != NULL)
        {
          device_refresh (d, ip);
          device_emit_changed (self, d);
        }
    }
}

static void
bt_client_drop_manager (BtClient *self, gboolean emit)
{
  GList *keys, *l;

  if (self->manager_cancellable != NULL)
    {
      g_cancellable_cancel (self->manager_cancellable);
      g_clear_object (&self->manager_cancellable);
    }
  if (self->manager != NULL)
    {
      g_signal_handlers_disconnect_by_data (self->manager, self);
      g_clear_object (&self->manager);
    }

  keys = g_hash_table_get_keys (self->devices);
  for (l = keys; l != NULL; l = l->next)
    {
      if (emit)
        g_signal_emit (self, signals[SIGNAL_DEVICE_REMOVED], 0, l->data);
      g_hash_table_remove (self->devices, l->data);
    }
  g_list_free (keys);

  g_clear_pointer (&self->adapter_path, g_free);
  self->discovery_ours = FALSE;
  self->discovery_busy = FALSE;
  self->power_busy = FALSE;
  clear_scan_timeout (self);
  self->availability = BT_AVAILABILITY_NO_SERVICE;

  if (emit)
    emit_adapter_changed (self);
}

static void
on_manager_ready (GObject *src, GAsyncResult *res, gpointer data)
{
  BtClient *self = data;
  GError *error = NULL;
  GDBusObjectManager *m = g_dbus_object_manager_client_new_for_bus_finish (res, &error);

  if (m == NULL)
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        bt_warn ("could not create BlueZ object manager: %s", error->message);
      g_error_free (error);
      g_object_unref (self);
      return;
    }

  if (self->shut_down || self->manager != NULL)
    {
      g_object_unref (m);
      g_object_unref (self);
      return;
    }

  self->manager = m;
  g_signal_connect (m, "object-added", G_CALLBACK (on_object_added_removed), self);
  g_signal_connect (m, "object-removed", G_CALLBACK (on_object_added_removed), self);
  g_signal_connect (m, "interface-added", G_CALLBACK (on_interface_added_removed), self);
  g_signal_connect (m, "interface-removed", G_CALLBACK (on_interface_added_removed), self);
  g_signal_connect (m, "interface-proxy-properties-changed", G_CALLBACK (on_props_changed), self);

  bt_debug ("connected to BlueZ object manager");
  bt_client_resync (self);
  emit_adapter_changed (self);
  g_object_unref (self);
}

static void
on_name_appeared (GDBusConnection *c, const gchar *name, const gchar *owner, gpointer data)
{
  BtClient *self = data;

  bt_debug ("%s appeared on the system bus (%s)", name, owner);
  bt_client_drop_manager (self, FALSE);
  self->manager_cancellable = g_cancellable_new ();
  g_dbus_object_manager_client_new_for_bus (G_BUS_TYPE_SYSTEM,
                                            G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_NONE,
                                            BLUEZ_SERVICE, "/",
                                            NULL, NULL, NULL,
                                            self->manager_cancellable,
                                            on_manager_ready, g_object_ref (self));
}

static void
on_name_vanished (GDBusConnection *c, const gchar *name, gpointer data)
{
  BtClient *self = data;

  bt_debug ("%s is not on the system bus", name);
  bt_client_drop_manager (self, TRUE);
}

/* ------------------------------------------------------------------ lifecycle */

static void
bt_client_init (BtClient *self)
{
  self->devices = g_hash_table_new_full (g_str_hash, g_str_equal, NULL,
                                         (GDestroyNotify) bt_device_free);
  self->cancellable = g_cancellable_new ();
  self->availability = BT_AVAILABILITY_NO_SERVICE;
}

void
bt_client_shutdown (BtClient *self)
{
  if (self->shut_down)
    return;
  self->shut_down = TRUE;

  g_cancellable_cancel (self->cancellable);
  clear_scan_timeout (self);
  if (self->name_watch != 0)
    {
      g_bus_unwatch_name (self->name_watch);
      self->name_watch = 0;
    }
  bt_client_drop_manager (self, FALSE);
}

static void
bt_client_dispose (GObject *object)
{
  BtClient *self = BT_CLIENT (object);

  bt_client_shutdown (self);
  G_OBJECT_CLASS (bt_client_parent_class)->dispose (object);
}

static void
bt_client_finalize (GObject *object)
{
  BtClient *self = BT_CLIENT (object);

  g_hash_table_unref (self->devices);
  g_object_unref (self->cancellable);
  G_OBJECT_CLASS (bt_client_parent_class)->finalize (object);
}

static void
bt_client_class_init (BtClientClass *klass)
{
  GObjectClass *oc = G_OBJECT_CLASS (klass);

  oc->dispose = bt_client_dispose;
  oc->finalize = bt_client_finalize;

  signals[SIGNAL_ADAPTER_CHANGED] =
    g_signal_new ("adapter-changed", BT_TYPE_CLIENT, G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, NULL, G_TYPE_NONE, 0);
  signals[SIGNAL_DEVICE_ADDED] =
    g_signal_new ("device-added", BT_TYPE_CLIENT, G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_POINTER);
  signals[SIGNAL_DEVICE_CHANGED] =
    g_signal_new ("device-changed", BT_TYPE_CLIENT, G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_POINTER);
  signals[SIGNAL_DEVICE_REMOVED] =
    g_signal_new ("device-removed", BT_TYPE_CLIENT, G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_STRING);
  signals[SIGNAL_ERROR] =
    g_signal_new ("error", BT_TYPE_CLIENT, G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_STRING);
}

BtClient *
bt_client_new (void)
{
  BtClient *self = g_object_new (BT_TYPE_CLIENT, NULL);

  self->name_watch = g_bus_watch_name (G_BUS_TYPE_SYSTEM, BLUEZ_SERVICE,
                                       G_BUS_NAME_WATCHER_FLAGS_AUTO_START,
                                       on_name_appeared, on_name_vanished,
                                       self, NULL);
  return self;
}

/* ------------------------------------------------------------------ getters */

BtAvailability
bt_client_get_availability (BtClient *self)
{
  return self->availability;
}

gboolean
bt_client_get_powered (BtClient *self)
{
  GDBusProxy *a = get_adapter (self);
  gboolean v = FALSE;

  if (a != NULL)
    {
      v = prop_bool (a, "Powered");
      g_object_unref (a);
    }
  return v;
}

gboolean
bt_client_get_discovering (BtClient *self)
{
  GDBusProxy *a = get_adapter (self);
  gboolean v = FALSE;

  if (a != NULL)
    {
      v = prop_bool (a, "Discovering");
      g_object_unref (a);
    }
  return v;
}

gboolean
bt_client_is_scanning_by_us (BtClient *self)
{
  return self->discovery_ours;
}

gboolean
bt_client_is_power_busy (BtClient *self)
{
  return self->power_busy;
}

const gchar *
bt_client_get_adapter_alias (BtClient *self)
{
  /* Not cached as a string; the UI does not need it yet. Kept for API symmetry. */
  return NULL;
}

GList *
bt_client_get_devices (BtClient *self)
{
  return g_hash_table_get_values (self->devices);
}

const BtDevice *
bt_client_get_device (BtClient *self, const gchar *path)
{
  return g_hash_table_lookup (self->devices, path);
}

/* ------------------------------------------------------------------ power */

static void
on_power_done (GObject *src, GAsyncResult *res, gpointer data)
{
  BtClient *self = data;
  GError *error = NULL;
  GVariant *r = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &error);

  if (r != NULL)
    g_variant_unref (r);

  if (!self->shut_down)
    {
      self->power_busy = FALSE;
      if (error != NULL)
        report_error (self, error, "Setting Powered failed");
      emit_adapter_changed (self);
    }
  g_clear_error (&error);
  g_object_unref (self);
}

static void
set_powered_call (BtClient *self, gboolean on)
{
  GDBusProxy *a = get_adapter (self);

  if (a == NULL)
    {
      self->power_busy = FALSE;
      emit_adapter_changed (self);
      return;
    }

  g_dbus_connection_call (g_dbus_proxy_get_connection (a), BLUEZ_SERVICE,
                          self->adapter_path, IFACE_PROPS, "Set",
                          g_variant_new ("(ssv)", IFACE_ADAPTER, "Powered",
                                         g_variant_new_boolean (on)),
                          NULL, G_DBUS_CALL_FLAGS_NONE, 30000,
                          self->cancellable, on_power_done, g_object_ref (self));
  g_object_unref (a);
}

static void
on_stop_before_power_off (GObject *src, GAsyncResult *res, gpointer data)
{
  BtClient *self = data;
  GVariant *r = g_dbus_proxy_call_finish (G_DBUS_PROXY (src), res, NULL);

  if (r != NULL)
    g_variant_unref (r);

  if (!self->shut_down)
    {
      self->discovery_ours = FALSE;
      self->discovery_busy = FALSE;
      clear_scan_timeout (self);
      set_powered_call (self, FALSE);
    }
  g_object_unref (self);
}

void
bt_client_set_powered (BtClient *self, gboolean on)
{
  GDBusProxy *a;

  if (self->adapter_path == NULL || self->power_busy)
    return;

  self->power_busy = TRUE;
  emit_adapter_changed (self);

  /* Stop our own discovery before powering off, never someone else's. */
  if (!on && self->discovery_ours && (a = get_adapter (self)) != NULL)
    {
      g_dbus_proxy_call (a, "StopDiscovery", NULL, G_DBUS_CALL_FLAGS_NONE, 10000,
                         self->cancellable, on_stop_before_power_off,
                         g_object_ref (self));
      g_object_unref (a);
      return;
    }
  set_powered_call (self, on);
}

/* ------------------------------------------------------------------ discovery */

static gboolean
on_scan_timeout (gpointer data)
{
  BtClient *self = data;

  self->scan_timeout = 0;
  bt_debug ("scan timeout reached, stopping our discovery session");
  bt_client_stop_discovery (self);
  return G_SOURCE_REMOVE;
}

static void
on_start_discovery_done (GObject *src, GAsyncResult *res, gpointer data)
{
  BtClient *self = data;
  GError *error = NULL;
  GVariant *r = g_dbus_proxy_call_finish (G_DBUS_PROXY (src), res, &error);

  if (r != NULL)
    g_variant_unref (r);

  if (!self->shut_down)
    {
      self->discovery_busy = FALSE;
      if (error == NULL)
        self->discovery_ours = TRUE;
      else
        {
          gchar *remote = g_dbus_error_get_remote_error (error);
          /* BlueZ: InProgress means THIS client already has a session. */
          if (remote != NULL && g_str_has_suffix (remote, "Error.InProgress"))
            self->discovery_ours = TRUE;
          else
            report_error (self, error, "StartDiscovery failed");
          g_free (remote);
        }

      clear_scan_timeout (self);
      if (self->discovery_ours)
        self->scan_timeout = g_timeout_add_seconds (BT_SCAN_TIMEOUT_SECONDS,
                                                    on_scan_timeout, self);
      emit_adapter_changed (self);
    }
  g_clear_error (&error);
  g_object_unref (self);
}

void
bt_client_start_discovery (BtClient *self)
{
  GDBusProxy *a;

  if (self->discovery_busy || self->discovery_ours || self->power_busy ||
      !bt_client_get_powered (self))
    return;
  if ((a = get_adapter (self)) == NULL)
    return;

  self->discovery_busy = TRUE;
  g_dbus_proxy_call (a, "StartDiscovery", NULL, G_DBUS_CALL_FLAGS_NONE, 30000,
                     self->cancellable, on_start_discovery_done, g_object_ref (self));
  g_object_unref (a);
  emit_adapter_changed (self);
}

static void
on_stop_discovery_done (GObject *src, GAsyncResult *res, gpointer data)
{
  BtClient *self = data;
  GError *error = NULL;
  GVariant *r = g_dbus_proxy_call_finish (G_DBUS_PROXY (src), res, &error);

  if (r != NULL)
    g_variant_unref (r);

  if (!self->shut_down)
    {
      self->discovery_busy = FALSE;
      self->discovery_ours = FALSE;
      clear_scan_timeout (self);
      /* NotReady / Failed here just mean there was nothing left to stop. */
      if (error != NULL)
        bt_debug ("StopDiscovery: %s", error->message);
      emit_adapter_changed (self);
    }
  g_clear_error (&error);
  g_object_unref (self);
}

void
bt_client_stop_discovery (BtClient *self)
{
  GDBusProxy *a;

  /* Ownership: only stop a session this client started. */
  if (!self->discovery_ours || self->discovery_busy)
    return;
  if ((a = get_adapter (self)) == NULL)
    {
      self->discovery_ours = FALSE;
      return;
    }

  self->discovery_busy = TRUE;
  g_dbus_proxy_call (a, "StopDiscovery", NULL, G_DBUS_CALL_FLAGS_NONE, 10000,
                     self->cancellable, on_stop_discovery_done, g_object_ref (self));
  g_object_unref (a);
  emit_adapter_changed (self);
}

/* ------------------------------------------------------------ pair / connect */

typedef enum { CALL_PAIR, CALL_PAIR_THEN_CONNECT, CALL_CONNECT, CALL_DISCONNECT } CallKind;

typedef struct
{
  BtClient *self;
  gchar    *path;
  CallKind  kind;
} DeviceCall;

typedef struct
{
  BtClient *self;
  gchar    *path;
} ResetData;

static void device_call (BtClient *self, const gchar *path, CallKind kind);

static gboolean
reset_failed_cb (gpointer data)
{
  ResetData *rd = data;
  BtDevice *d;

  if (!rd->self->shut_down &&
      (d = g_hash_table_lookup (rd->self->devices, rd->path)) != NULL &&
      d->op == BT_DEVICE_OP_FAILED)
    device_set_op (rd->self, d, BT_DEVICE_OP_NONE, NULL);

  g_object_unref (rd->self);
  g_free (rd->path);
  g_free (rd);
  return G_SOURCE_REMOVE;
}

static void
on_device_call_done (GObject *src, GAsyncResult *res, gpointer data)
{
  DeviceCall *dc = data;
  BtClient *self = dc->self;
  GError *error = NULL;
  GVariant *r = g_dbus_proxy_call_finish (G_DBUS_PROXY (src), res, &error);
  BtDevice *d;

  if (r != NULL)
    g_variant_unref (r);

  if (!self->shut_down && (d = g_hash_table_lookup (self->devices, dc->path)) != NULL)
    {
      gchar *remote = error != NULL ? g_dbus_error_get_remote_error (error) : NULL;
      gboolean benign = remote != NULL &&
                        (g_str_has_suffix (remote, "Error.AlreadyConnected") ||
                         g_str_has_suffix (remote, "Error.AlreadyExists"));
      g_free (remote);

      if (error != NULL && !benign)
        {
          ResetData *rd = g_new0 (ResetData, 1);
          gchar *msg = describe_error (error);

          bt_warn ("%s: %s", d->path, msg);
          device_set_op (self, d, BT_DEVICE_OP_FAILED, msg);
          emit_error (self, msg);
          g_free (msg);

          rd->self = g_object_ref (self);
          rd->path = g_strdup (dc->path);
          g_timeout_add_seconds (BT_FAILED_RESET_SECONDS, reset_failed_cb, rd);
        }
      else if (dc->kind == CALL_PAIR_THEN_CONNECT)
        {
          device_call (self, dc->path, CALL_CONNECT);   /* sets the next op itself */
        }
      else
        {
          device_refresh (d, G_DBUS_PROXY (src));
          device_set_op (self, d, BT_DEVICE_OP_NONE, NULL);
        }
    }

  g_clear_error (&error);
  g_object_unref (self);
  g_free (dc->path);
  g_free (dc);
}

static void
device_call (BtClient *self, const gchar *path, CallKind kind)
{
  BtDevice   *d = g_hash_table_lookup (self->devices, path);
  GDBusProxy *p;
  DeviceCall *dc;
  const gchar *method;
  BtDeviceOp op;
  gint timeout;

  if (d == NULL || (p = get_iface (self, path, IFACE_DEVICE)) == NULL)
    return;

  switch (kind)
    {
    case CALL_PAIR:
    case CALL_PAIR_THEN_CONNECT:
      method = "Pair"; op = BT_DEVICE_OP_PAIRING; timeout = BT_PAIR_TIMEOUT_MS; break;
    case CALL_CONNECT:
      method = "Connect"; op = BT_DEVICE_OP_CONNECTING; timeout = BT_CONNECT_TIMEOUT_MS; break;
    default:
      method = "Disconnect"; op = BT_DEVICE_OP_DISCONNECTING; timeout = BT_DISCONNECT_TIMEOUT_MS; break;
    }

  dc = g_new0 (DeviceCall, 1);
  dc->self = g_object_ref (self);
  dc->path = g_strdup (path);
  dc->kind = kind;

  device_set_op (self, d, op, NULL);
  bt_debug ("%s %s", method, path);
  g_dbus_proxy_call (p, method, NULL, G_DBUS_CALL_FLAGS_NONE, timeout,
                     self->cancellable, on_device_call_done, dc);
  g_object_unref (p);
}

static gboolean
device_idle (BtClient *self, const gchar *path)
{
  const BtDevice *d = g_hash_table_lookup (self->devices, path);
  return d != NULL && (d->op == BT_DEVICE_OP_NONE || d->op == BT_DEVICE_OP_FAILED);
}

void
bt_client_connect_device (BtClient *self, const gchar *path)
{
  const BtDevice *d;

  if (!device_idle (self, path))
    return;
  d = g_hash_table_lookup (self->devices, path);
  device_call (self, path, d->paired ? CALL_CONNECT : CALL_PAIR_THEN_CONNECT);
}

void
bt_client_disconnect_device (BtClient *self, const gchar *path)
{
  if (device_idle (self, path))
    device_call (self, path, CALL_DISCONNECT);
}

void
bt_client_pair_device (BtClient *self, const gchar *path)
{
  if (device_idle (self, path))
    device_call (self, path, CALL_PAIR);
}
