#ifndef CC_DBUS_UTIL_H
#define CC_DBUS_UTIL_H

#include <gio/gio.h>

G_BEGIN_DECLS

/* ok == FALSE -> error is set. Not called if the operation was cancelled. */
typedef void (*CcDbusDone) (gboolean ok, const GError *error, gpointer user_data);

/* org.freedesktop.DBus.Properties.Set; `value` is consumed (floating ok). */
void cc_dbus_set_property (GDBusConnection *conn, const gchar *name,
                           const gchar *path, const gchar *iface,
                           const gchar *prop, GVariant *value,
                           GCancellable *cancel, CcDbusDone done,
                           gpointer user_data);

/* Strip "GDBus.Error:org.foo.Bar: " prefixes so messages are readable. */
gchar *cc_dbus_error_message (const GError *error);

G_END_DECLS
#endif
