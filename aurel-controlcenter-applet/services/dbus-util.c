#include "services/dbus-util.h"

typedef struct { CcDbusDone done; gpointer data; } SetCtx;

static void
set_finished (GObject *src, GAsyncResult *res, gpointer user_data)
{
  SetCtx *ctx = user_data;
  GError *err = NULL;
  GVariant *ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &err);

  if (ret)
    g_variant_unref (ret);

  if (!(err && g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED)) && ctx->done)
    ctx->done (err == NULL, err, ctx->data);

  g_clear_error (&err);
  g_free (ctx);
}

void
cc_dbus_set_property (GDBusConnection *conn, const gchar *name,
                      const gchar *path, const gchar *iface, const gchar *prop,
                      GVariant *value, GCancellable *cancel, CcDbusDone done,
                      gpointer user_data)
{
  SetCtx *ctx = g_new0 (SetCtx, 1);
  ctx->done = done;
  ctx->data = user_data;

  g_dbus_connection_call (conn, name, path, "org.freedesktop.DBus.Properties",
                          "Set", g_variant_new ("(ssv)", iface, prop, value),
                          NULL, G_DBUS_CALL_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION,
                          30000, cancel, set_finished, ctx);
}

gchar *
cc_dbus_error_message (const GError *error)
{
  gchar *msg = g_strdup (error ? error->message : "Unknown error");
  GError tmp = { error ? error->domain : 0, error ? error->code : 0, msg };
  if (error && g_dbus_error_is_remote_error (&tmp))
    g_dbus_error_strip_remote_error (&tmp);
  return msg;
}
