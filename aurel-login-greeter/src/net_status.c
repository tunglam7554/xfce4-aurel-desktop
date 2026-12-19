#include "status_backends.h"
#include <gio/gio.h>

#define NM_NAME "org.freedesktop.NetworkManager"
#define NM_PATH "/org/freedesktop/NetworkManager"

static GDBusConnection *bus;
static StatusIconCb out;
static gpointer out_ud;
static guint pending_id;
static gboolean nm_present;

/* Returns the unwrapped property value (caller unrefs) or NULL. */
static GVariant *get_prop(const char *path, const char *iface, const char *prop)
{
    GError *e = NULL;
    GVariant *r = g_dbus_connection_call_sync(bus, NM_NAME, path, "org.freedesktop.DBus.Properties", "Get",
                                              g_variant_new("(ss)", iface, prop), G_VARIANT_TYPE("(v)"),
                                              G_DBUS_CALL_FLAGS_NO_AUTO_START, 500, NULL, &e);
    if (!r) { g_clear_error(&e); return NULL; }
    GVariant *v = NULL;
    g_variant_get(r, "(v)", &v);
    g_variant_unref(r);
    return v;
}

static const char *wifi_strength_icon(void)
{
    int strength = -1;
    GVariant *pc = get_prop(NM_PATH, NM_NAME, "PrimaryConnection");
    if (pc) {
        GVariant *devs = get_prop(g_variant_get_string(pc, NULL), NM_NAME ".Connection.Active", "Devices");
        if (devs && g_variant_n_children(devs) > 0) {
            GVariant *d0 = g_variant_get_child_value(devs, 0);
            GVariant *ap = get_prop(g_variant_get_string(d0, NULL), NM_NAME ".Device.Wireless", "ActiveAccessPoint");
            if (ap) {
                const char *ap_path = g_variant_get_string(ap, NULL);
                if (g_strcmp0(ap_path, "/") != 0) {
                    GVariant *st = get_prop(ap_path, NM_NAME ".AccessPoint", "Strength");
                    if (st) { strength = g_variant_get_byte(st); g_variant_unref(st); }
                }
                g_variant_unref(ap);
            }
            g_variant_unref(d0);
        }
        if (devs) g_variant_unref(devs);
        g_variant_unref(pc);
    }
    if (strength < 0)  return "network-wireless-signal-good-symbolic";
    if (strength >= 80) return "network-wireless-signal-excellent-symbolic";
    if (strength >= 55) return "network-wireless-signal-good-symbolic";
    if (strength >= 30) return "network-wireless-signal-ok-symbolic";
    if (strength >= 5)  return "network-wireless-signal-weak-symbolic";
    return "network-wireless-signal-none-symbolic";
}

static void refresh(void)
{
    if (!nm_present) { out(NULL, out_ud); return; }

    GVariant *v = get_prop(NM_PATH, NM_NAME, "State");
    if (!v) { out(NULL, out_ud); return; }
    guint32 state = g_variant_get_uint32(v);   /* 20 disc, 40 connecting, 50/60/70 connected */
    g_variant_unref(v);

    gboolean wifi_on = TRUE;
    v = get_prop(NM_PATH, NM_NAME, "WirelessEnabled");
    if (v) { wifi_on = g_variant_get_boolean(v); g_variant_unref(v); }

    const char *icon;
    if (state >= 50) {
        char *type = NULL;
        v = get_prop(NM_PATH, NM_NAME, "PrimaryConnectionType");
        if (v) { type = g_variant_dup_string(v, NULL); g_variant_unref(v); }
        icon = g_strcmp0(type, "802-11-wireless") == 0 ? wifi_strength_icon() : "network-wired-symbolic";
        g_free(type);
    } else if (state == 40) {
        icon = "network-wireless-acquiring-symbolic";
    } else if (!wifi_on) {
        icon = "network-wireless-disabled-symbolic";
    } else {
        icon = "network-wireless-offline-symbolic";
    }
    out(icon, out_ud);
}

static gboolean do_refresh(gpointer ud)
{
    (void)ud;
    pending_id = 0;
    refresh();
    return G_SOURCE_REMOVE;
}

static void schedule(void)
{
    if (!pending_id) pending_id = g_timeout_add(300, do_refresh, NULL); /* debounce signal bursts */
}

static void on_signal(GDBusConnection *c, const gchar *s, const gchar *p, const gchar *i, const gchar *n,
                      GVariant *params, gpointer ud)
{
    (void)c; (void)s; (void)p; (void)i; (void)n; (void)params; (void)ud;
    schedule();
}

static void on_appeared(GDBusConnection *c, const gchar *name, const gchar *owner, gpointer ud)
{
    (void)c; (void)name; (void)owner; (void)ud;
    nm_present = TRUE;
    schedule();
}

static void on_vanished(GDBusConnection *c, const gchar *name, gpointer ud)
{
    (void)c; (void)name; (void)ud;
    nm_present = FALSE;
    out(NULL, out_ud);
}

static gboolean poll_cb(gpointer ud) { (void)ud; refresh(); return G_SOURCE_CONTINUE; }

void net_status_start(StatusIconCb cb, gpointer ud)
{
    out = cb; out_ud = ud;
    GError *e = NULL;
    bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &e);
    if (!bus) {
        g_message("net status: no system bus (%s)", e->message);
        g_error_free(e);
        cb(NULL, ud);
        return;
    }
    g_dbus_connection_signal_subscribe(bus, NM_NAME, "org.freedesktop.DBus.Properties", "PropertiesChanged",
                                       NULL, NULL, G_DBUS_SIGNAL_FLAGS_NONE, on_signal, NULL, NULL);
    g_bus_watch_name_on_connection(bus, NM_NAME, G_BUS_NAME_WATCHER_FLAGS_NONE,
                                   on_appeared, on_vanished, NULL, NULL);
    g_timeout_add_seconds(15, poll_cb, NULL);   /* safety net */
}
