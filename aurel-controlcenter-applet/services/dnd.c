/* Do Not Disturb. We never implement a notification daemon; we detect which
 * one owns org.freedesktop.Notifications and drive its own DND switch:
 *   - Xfce Notify Daemon : xfconf channel "xfce4-notifyd", /do-not-disturb
 *                          (xfconf property-changed signal)
 *   - dunst              : org.dunstproject.cmd0 "paused" (D-Bus property)
 * Anything else -> tile disabled with an explanation. */
#include "services/services.h"
#include "services/dbus-util.h"
#include <xfconf/xfconf.h>
#include <string.h>

#define NOTIF_NAME  "org.freedesktop.Notifications"
#define NOTIF_PATH  "/org/freedesktop/Notifications"
#define DUNST_PATH  "/org/dunstproject/cmd0"
#define DUNST_IFACE "org.dunstproject.cmd0"
#define XFCE_CHAN   "xfce4-notifyd"
#define XFCE_PROP   "/do-not-disturb"

typedef enum { BE_NONE, BE_XFCE, BE_DUNST } Backend;

typedef struct {
  GCancellable    *cancel;
  GDBusConnection *conn;
  guint            watch_id;
  guint            sub_id;
  Backend          backend;
  XfconfChannel   *chan;
  gulong           chan_sig;
  gboolean         xfconf_ok;
} Priv;

static void
teardown_backend (Priv *p)
{
  if (p->chan && p->chan_sig)
    g_signal_handler_disconnect (p->chan, p->chan_sig);
  p->chan = NULL;
  p->chan_sig = 0;
  if (p->sub_id && p->conn)
    g_dbus_connection_signal_unsubscribe (p->conn, p->sub_id);
  p->sub_id = 0;
  p->backend = BE_NONE;
}

/* ---- xfce4-notifyd ---------------------------------------------------- */

static void
on_xfconf_changed (XfconfChannel *ch, const gchar *prop, const GValue *val, gpointer data)
{
  CcService *s = data;
  cc_service_update (s, CC_AVAIL_AVAILABLE,
                     xfconf_channel_get_bool (ch, XFCE_PROP, FALSE), NULL);
}

static void
setup_xfce (CcService *s)
{
  Priv *p = s->priv;
  if (!p->xfconf_ok)
    {
      GError *err = NULL;
      p->xfconf_ok = xfconf_init (&err);
      if (!p->xfconf_ok)
        {
          cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE, "xfconf is not available");
          g_clear_error (&err);
          return;
        }
    }
  p->backend = BE_XFCE;
  p->chan = xfconf_channel_get (XFCE_CHAN);
  p->chan_sig = g_signal_connect (p->chan, "property-changed::" XFCE_PROP,
                                  G_CALLBACK (on_xfconf_changed), s);
  cc_service_update (s, CC_AVAIL_AVAILABLE,
                     xfconf_channel_get_bool (p->chan, XFCE_PROP, FALSE), NULL);
}

/* ---- dunst ------------------------------------------------------------ */

static void
on_dunst_props (GDBusConnection *c, const gchar *sender, const gchar *path,
                const gchar *iface, const gchar *signal, GVariant *params, gpointer data)
{
  CcService *s = data;
  gboolean b;
  GVariant *changed = g_variant_get_child_value (params, 1);
  if (g_variant_lookup (changed, "paused", "b", &b))
    cc_service_update (s, CC_AVAIL_AVAILABLE, b, NULL);
  g_variant_unref (changed);
}

static void
dunst_get_done (GObject *src, GAsyncResult *res, gpointer data)
{
  GError *err = NULL;
  GVariant *ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &err);
  CcService *s;

  if (err && g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    {
      g_error_free (err);
      return;
    }
  s = data;
  if (ret)
    {
      GVariant *v, *inner;
      g_variant_get (ret, "(@v)", &v);
      inner = g_variant_get_variant (v);
      cc_service_update (s, CC_AVAIL_AVAILABLE, g_variant_get_boolean (inner), NULL);
      g_variant_unref (inner);
      g_variant_unref (v);
      g_variant_unref (ret);
    }
  else
    {
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE, "dunst does not expose its pause state");
      g_clear_error (&err);
    }
}

static void
setup_dunst (CcService *s)
{
  Priv *p = s->priv;
  p->backend = BE_DUNST;
  p->sub_id = g_dbus_connection_signal_subscribe (p->conn, NOTIF_NAME,
      "org.freedesktop.DBus.Properties", "PropertiesChanged", DUNST_PATH, DUNST_IFACE,
      G_DBUS_SIGNAL_FLAGS_NONE, on_dunst_props, s, NULL);
  g_dbus_connection_call (p->conn, NOTIF_NAME, DUNST_PATH, "org.freedesktop.DBus.Properties",
                          "Get", g_variant_new ("(ss)", DUNST_IFACE, "paused"),
                          G_VARIANT_TYPE ("(v)"), G_DBUS_CALL_FLAGS_NONE, -1,
                          p->cancel, dunst_get_done, s);
}

/* ---- daemon detection --------------------------------------------------- */

static void
server_info_done (GObject *src, GAsyncResult *res, gpointer data)
{
  GError *err = NULL;
  GVariant *ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &err);
  CcService *s;
  Priv *p;
  gchar *name = NULL;

  if (err && g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    {
      g_error_free (err);
      return;
    }
  s = data;
  p = s->priv;
  teardown_backend (p);

  if (!ret)
    {
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE, "Cannot identify the notification daemon");
      g_clear_error (&err);
      return;
    }
  g_variant_get (ret, "(&s&s&s&s)", &name, NULL, NULL, NULL);
  name = g_strdup (name);
  g_variant_unref (ret);

  gchar *lower = g_ascii_strdown (name, -1);
  if (strstr (lower, "xfce"))
    setup_xfce (s);
  else if (strstr (lower, "dunst"))
    setup_dunst (s);
  else
    {
      gchar *why = g_strdup_printf ("The notification daemon \"%s\" has no Do Not Disturb support", name);
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE, why);
      g_free (why);
    }
  g_free (lower);
  g_free (name);
}

static void
name_appeared (GDBusConnection *conn, const gchar *name, const gchar *owner, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  g_clear_object (&p->conn);
  p->conn = g_object_ref (conn);
  g_dbus_connection_call (conn, NOTIF_NAME, NOTIF_PATH, NOTIF_NAME, "GetServerInformation",
                          NULL, G_VARIANT_TYPE ("(ssss)"), G_DBUS_CALL_FLAGS_NONE, 5000,
                          p->cancel, server_info_done, s);
}

static void
name_vanished (GDBusConnection *conn, const gchar *name, gpointer data)
{
  CcService *s = data;
  Priv *p = s->priv;
  teardown_backend (p);
  g_clear_object (&p->conn);
  cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE, "No notification daemon is running");
}

/* ---- toggle ------------------------------------------------------------- */

static void
dunst_set_done (gboolean ok, const GError *error, gpointer data)
{
  CcService *s = data;
  cc_service_set_busy (s, FALSE);
  if (!ok)
    {
      gchar *msg = cc_dbus_error_message (error);
      cc_service_set_error (s, msg);
      g_warning ("Do Not Disturb change failed: %s", msg);
      g_free (msg);
    }
}

static void
dnd_toggle (CcService *s)
{
  Priv *p = s->priv;
  if (s->busy || s->availability != CC_AVAIL_AVAILABLE)
    return;
  cc_service_set_error (s, NULL);

  if (p->backend == BE_XFCE && p->chan)
    {
      /* xfconf has no async API; this is a single tiny local call. The state
       * is then confirmed by xfconf's property-changed signal. */
      if (!xfconf_channel_set_bool (p->chan, XFCE_PROP, !s->enabled))
        {
          cc_service_set_error (s, "Could not write the xfce4-notifyd setting");
          g_warning ("Do Not Disturb change failed: could not write the xfce4-notifyd setting");
        }
    }
  else if (p->backend == BE_DUNST && p->conn)
    {
      cc_service_set_busy (s, TRUE);
      cc_dbus_set_property (p->conn, NOTIF_NAME, DUNST_PATH, DUNST_IFACE, "paused",
                            g_variant_new_boolean (!s->enabled), p->cancel,
                            dunst_set_done, s);
    }
}

static void
dnd_start (CcService *s)
{
  Priv *p = s->priv;
  p->watch_id = g_bus_watch_name (G_BUS_TYPE_SESSION, NOTIF_NAME,
                                  G_BUS_NAME_WATCHER_FLAGS_NONE,
                                  name_appeared, name_vanished, s, NULL);
}

static void
dnd_finalize (CcService *s)
{
  Priv *p = s->priv;
  g_cancellable_cancel (p->cancel);
  teardown_backend (p);
  if (p->watch_id)
    g_bus_unwatch_name (p->watch_id);
  g_clear_object (&p->conn);
  if (p->xfconf_ok)
    xfconf_shutdown ();
  g_object_unref (p->cancel);
  g_free (p);
}

CcService *
cc_dnd_service_new (void)
{
  CcService *s = g_new0 (CcService, 1);
  Priv *p = g_new0 (Priv, 1);
  p->cancel = g_cancellable_new ();
  s->priv = p;
  s->id = "dnd";
  s->label = "Do Not Disturb";
  s->icon_on = "notification-disabled-symbolic";
  s->icon_off = "notification-symbolic";
  s->start = dnd_start;
  s->toggle = dnd_toggle;
  s->finalize = dnd_finalize;
  return s;
}
