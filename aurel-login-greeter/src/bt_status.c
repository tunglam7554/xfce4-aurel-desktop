#include "status_backends.h"
#include <gio/gio.h>

#define BZ_NAME "org.bluez"

static GDBusConnection *bus;
static StatusIconCb out;
static gpointer out_ud;
static guint pending_id;
static gboolean bz_present;

static void refresh(void)
{
    if (!bz_present) { out(NULL, out_ud); return; }

    GError *e = NULL;
    GVariant *r = g_dbus_connection_call_sync(bus, BZ_NAME, "/", "org.freedesktop.DBus.ObjectManager",
                                              "GetManagedObjects", NULL, G_VARIANT_TYPE("(a{oa{sa{sv}}})"),
                                              G_DBUS_CALL_FLAGS_NO_AUTO_START, 800, NULL, &e);
    if (!r) { g_clear_error(&e); out(NULL, out_ud); return; }

    gboolean has_adapter = FALSE, powered = FALSE, connected = FALSE;
    GVariant *objs = NULL;
    g_variant_get(r, "(@a{oa{sa{sv}}})", &objs);

    GVariantIter oi;
    const char *path;
    GVariant *ifaces;
    g_variant_iter_init(&oi, objs);
    while (g_variant_iter_next(&oi, "{&o@a{sa{sv}}}", &path, &ifaces)) {
        GVariantIter ii;
        const char *iname;
        GVariant *props;
        g_variant_iter_init(&ii, ifaces);
        while (g_variant_iter_next(&ii, "{&s@a{sv}}", &iname, &props)) {
            gboolean b;
            if (g_strcmp0(iname, "org.bluez.Adapter1") == 0) {
                has_adapter = TRUE;
                if (g_variant_lookup(props, "Powered", "b", &b) && b) powered = TRUE;
            } else if (g_strcmp0(iname, "org.bluez.Device1") == 0) {
                if (g_variant_lookup(props, "Connected", "b", &b) && b) connected = TRUE;
            }
            g_variant_unref(props);
        }
        g_variant_unref(ifaces);
    }
    g_variant_unref(objs);
    g_variant_unref(r);

    if (!has_adapter)      out(NULL, out_ud);
    else if (!powered)     out("bluetooth-disabled-symbolic", out_ud);
    else if (connected)    out("bluetooth-active-symbolic", out_ud);
    else                   out("bluetooth-active-symbolic", out_ud);  /* powered, idle */
}

static gboolean do_refresh(gpointer ud) { (void)ud; pending_id = 0; refresh(); return G_SOURCE_REMOVE; }
static void schedule(void) { if (!pending_id) pending_id = g_timeout_add(300, do_refresh, NULL); }

static void on_signal(GDBusConnection *c, const gchar *s, const gchar *p, const gchar *i, const gchar *n,
                      GVariant *params, gpointer ud)
{
    (void)c; (void)s; (void)params; (void)ud;
    g_debug("bluez signal %s %s.%s", p, i, n);
    schedule();
}

static void on_appeared(GDBusConnection *c, const gchar *name, const gchar *owner, gpointer ud)
{
    (void)c; (void)name; (void)owner; (void)ud;
    bz_present = TRUE;
    schedule();
}

static void on_vanished(GDBusConnection *c, const gchar *name, gpointer ud)
{
    (void)c; (void)name; (void)ud;
    bz_present = FALSE;
    out(NULL, out_ud);
}

void bt_status_start(StatusIconCb cb, gpointer ud)
{
    out = cb; out_ud = ud;
    GError *e = NULL;
    bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &e);
    if (!bus) {
        g_message("bluetooth status: no system bus (%s)", e->message);
        g_error_free(e);
        cb(NULL, ud);
        return;
    }
    /* only the signals that mean "state changed" (not every signal org.bluez emits) */
    g_dbus_connection_signal_subscribe(bus, BZ_NAME, "org.freedesktop.DBus.Properties", "PropertiesChanged",
                                       NULL, NULL, G_DBUS_SIGNAL_FLAGS_NONE, on_signal, NULL, NULL);
    g_dbus_connection_signal_subscribe(bus, BZ_NAME, "org.freedesktop.DBus.ObjectManager", NULL,
                                       NULL, NULL, G_DBUS_SIGNAL_FLAGS_NONE, on_signal, NULL, NULL);
    g_bus_watch_name_on_connection(bus, BZ_NAME, G_BUS_NAME_WATCHER_FLAGS_NONE,
                                   on_appeared, on_vanished, NULL, NULL);
}
