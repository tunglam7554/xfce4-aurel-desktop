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
  GError *copy;
  gchar *msg;

  if (error == NULL)
    return g_strdup ("Unknown error");

  /* g_dbus_error_strip_remote_error() frees and replaces ->message, so strip
   * a private copy and only then duplicate the resulting string. */
  copy = g_error_copy (error);
  g_dbus_error_strip_remote_error (copy);
  msg = g_strdup (copy->message);
  g_error_free (copy);
  return msg;
}
