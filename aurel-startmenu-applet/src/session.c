/* Session and power actions through xfce4-session (D-Bus first, CLI fallback). */
#include "session.h"
#include <gio/gio.h>

#define SM_NAME  "org.xfce.SessionManager"
#define SM_PATH  "/org/xfce/SessionManager"
#define SM_IFACE "org.xfce.Session.Manager"

static gboolean
call_session_manager (const gchar *method, GVariant *params, GError **error)
{
  GDBusConnection *bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, error);
  GVariant *reply;

  if (bus == NULL)
    {
      if (params != NULL)
        g_variant_unref (g_variant_ref_sink (params));
      return FALSE;
    }
  reply = g_dbus_connection_call_sync (bus, SM_NAME, SM_PATH, SM_IFACE, method, params,
                                       NULL, G_DBUS_CALL_FLAGS_NONE, 5000, NULL, error);
  g_object_unref (bus);
  if (reply == NULL)
    return FALSE;
  g_variant_unref (reply);
  return TRUE;
}

gboolean
session_is_available (void)
{
  gboolean available = FALSE;
  GDBusConnection *bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, NULL);

  if (bus != NULL)
    {
      GVariant *r = g_dbus_connection_call_sync (bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                 "org.freedesktop.DBus", "NameHasOwner",
                                                 g_variant_new ("(s)", SM_NAME), G_VARIANT_TYPE ("(b)"),
                                                 G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL);
      if (r != NULL)
        {
          g_variant_get (r, "(b)", &available);
          g_variant_unref (r);
        }
      g_object_unref (bus);
    }
  if (!available)
    {
      gchar *p = g_find_program_in_path ("xfce4-session-logout");
      available = (p != NULL);
      g_free (p);
    }
  return available;
}

static gboolean
run_action (const gchar *method, GVariant *params, const gchar *cli, GError **error)
{
  GError *dbus_err = NULL;

  if (call_session_manager (method, params, &dbus_err))
    return TRUE;
  g_debug ("D-Bus %s failed (%s), trying CLI", method, dbus_err->message);
  g_clear_error (&dbus_err);
  return g_spawn_command_line_async (cli, error);
}

gboolean
session_logout (GError **error)
{
  /* Logout (show_dialog = FALSE, allow_save = TRUE): we already asked for confirmation. */
  return run_action ("Logout", g_variant_new ("(bb)", FALSE, TRUE), "xfce4-session-logout --logout", error);
}

gboolean
session_shutdown (GError **error)
{
  /* Shutdown (allow_save = TRUE). The session manager uses logind/UPower/ConsoleKit. */
  return run_action ("Shutdown", g_variant_new ("(b)", TRUE), "xfce4-session-logout --halt", error);
}

gboolean
session_sleep (GError **error)
{
  gchar *cmd = g_find_program_in_path ("xfce4-session-logout");
  gboolean ok;
  if (!cmd) { g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "xfce4-session-logout is unavailable"); return FALSE; }
  ok = g_spawn_async (NULL, (gchar *[]){ cmd, "--suspend", NULL }, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, error);
  g_free (cmd);
  return ok;
}

gboolean
session_restart (GError **error)
{
  gchar *cmd = g_find_program_in_path ("xfce4-session-logout");
  gboolean ok;
  if (!cmd) { g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "xfce4-session-logout is unavailable"); return FALSE; }
  ok = g_spawn_async (NULL, (gchar *[]){ cmd, "--reboot", NULL }, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, error);
  g_free (cmd);
  return ok;
}

gboolean
session_switch_user (GError **error)
{
  gchar *cmd = g_find_program_in_path ("dm-tool");
  gboolean ok;
  if (!cmd) { g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "dm-tool is unavailable"); return FALSE; }
  ok = g_spawn_async (NULL, (gchar *[]){ cmd, "switch-to-greeter", NULL }, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, error);
  g_free (cmd);
  return ok;
}
