/* Command-line interface for controlling the running XFCE Start Menu plugin. */
#include "ipc.h"
#include <gio/gio.h>
#include <stdio.h>
#include <string.h>

#define CLI_VERSION "0.1.0"
#define IPC_TIMEOUT_MS 2000

static void
print_usage (FILE *out, const char *prog)
{
  fprintf (out,
           "Usage: %s [COMMAND]\n"
           "\n"
           "Control the running XFCE Start Menu panel plugin.\n"
           "\n"
           "Commands:\n"
           "  (none)    Toggle the Start Menu popup (default)\n"
           "  open      Open the Start Menu popup\n"
           "  close     Close the Start Menu popup\n"
           "  toggle    Toggle the Start Menu popup visibility\n"
           "\n"
           "Options:\n"
           "  -h, --help     Show this help message and exit\n"
           "  -v, --version  Show version information and exit\n",
           prog);
}

int
main (int argc, char *argv[])
{
  const gchar *method = "Toggle";
  GDBusConnection *conn = NULL;
  GVariant *res = NULL;
  GError *err = NULL;

  if (argc == 2)
    {
      const char *arg = argv[1];
      if (strcmp (arg, "open") == 0)
        method = "Open";
      else if (strcmp (arg, "close") == 0)
        method = "Close";
      else if (strcmp (arg, "toggle") == 0)
        method = "Toggle";
      else if (strcmp (arg, "-h") == 0 || strcmp (arg, "--help") == 0)
        {
          print_usage (stdout, argv[0]);
          return 0;
        }
      else if (strcmp (arg, "-v") == 0 || strcmp (arg, "--version") == 0)
        {
          printf ("xfce-start-menu %s\n", CLI_VERSION);
          return 0;
        }
      else
        {
          fprintf (stderr, "xfce-start-menu: unknown command '%s'\n", arg);
          print_usage (stderr, argv[0]);
          return 2;
        }
    }
  else if (argc > 2)
    {
      fprintf (stderr, "xfce-start-menu: too many arguments\n");
      print_usage (stderr, argv[0]);
      return 2;
    }

  conn = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, &err);
  if (conn == NULL)
    {
      fprintf (stderr,
               "xfce-start-menu: could not connect to session D-Bus: %s\n",
               err != NULL ? err->message : "unknown error");
      g_clear_error (&err);
      return 1;
    }

  res = g_dbus_connection_call_sync (conn,
                                     SM_DBUS_NAME,
                                     SM_DBUS_PATH,
                                     SM_DBUS_IFACE,
                                     method,
                                     NULL,
                                     NULL,
                                     G_DBUS_CALL_FLAGS_NO_AUTO_START,
                                     IPC_TIMEOUT_MS,
                                     NULL,
                                     &err);
  if (res == NULL)
    {
      if (err != NULL &&
          (g_error_matches (err, G_DBUS_ERROR, G_DBUS_ERROR_NAME_HAS_NO_OWNER) ||
           g_error_matches (err, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)))
        {
          fprintf (stderr,
                   "xfce-start-menu: Start Menu plugin is not running in this XFCE session.\n");
        }
      else
        {
          fprintf (stderr,
                   "xfce-start-menu: failed to invoke '%s': %s\n",
                   method,
                   err != NULL ? err->message : "unknown error");
        }
      g_clear_error (&err);
      g_object_unref (conn);
      return 1;
    }

  g_variant_unref (res);
  g_object_unref (conn);
  return 0;
}
