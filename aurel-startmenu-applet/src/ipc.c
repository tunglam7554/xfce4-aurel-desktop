/* Session D-Bus IPC server for controlling the running Start Menu plugin. */
#include "ipc.h"
#include <gio/gio.h>

struct _StartIpc {
  guint              owner_id;
  guint              reg_id;
  GDBusConnection   *connection;
  GDBusNodeInfo     *introspection;
  StartIpcActionFunc on_open;
  StartIpcActionFunc on_close;
  StartIpcActionFunc on_toggle;
  gpointer           user_data;
};

static const gchar INTROSPECTION_XML[] =
  "<node>"
  "  <interface name='" SM_DBUS_IFACE "'>"
  "    <method name='Open'/>"
  "    <method name='Close'/>"
  "    <method name='Toggle'/>"
  "  </interface>"
  "</node>";

static void
on_method_call (GDBusConnection       *connection,
                const gchar           *sender,
                const gchar           *object_path,
                const gchar           *interface_name,
                const gchar           *method_name,
                GVariant              *parameters,
                GDBusMethodInvocation *invocation,
                gpointer               user_data)
{
  StartIpc *ipc = user_data;

  (void) connection;
  (void) sender;
  (void) object_path;
  (void) interface_name;
  (void) parameters;

  if (g_strcmp0 (method_name, "Open") == 0)
    {
      if (ipc->on_open != NULL)
        ipc->on_open (ipc->user_data);
      g_dbus_method_invocation_return_value (invocation, NULL);
    }
  else if (g_strcmp0 (method_name, "Close") == 0)
    {
      if (ipc->on_close != NULL)
        ipc->on_close (ipc->user_data);
      g_dbus_method_invocation_return_value (invocation, NULL);
    }
  else if (g_strcmp0 (method_name, "Toggle") == 0)
    {
      if (ipc->on_toggle != NULL)
        ipc->on_toggle (ipc->user_data);
      g_dbus_method_invocation_return_value (invocation, NULL);
    }
  else
    {
      g_dbus_method_invocation_return_error (invocation,
                                             G_DBUS_ERROR,
                                             G_DBUS_ERROR_UNKNOWN_METHOD,
                                             "Unknown method: %s",
                                             method_name);
    }
}

static const GDBusInterfaceVTable interface_vtable = {
  on_method_call,
  NULL,
  NULL,
  { 0 }
};

static void
on_bus_acquired (GDBusConnection *connection,
                 const gchar     *name,
                 gpointer         user_data)
{
  StartIpc *ipc = user_data;
  GError *err = NULL;

  (void) name;

  ipc->connection = g_object_ref (connection);
  ipc->reg_id = g_dbus_connection_register_object (
    connection,
    SM_DBUS_PATH,
    ipc->introspection->interfaces[0],
    &interface_vtable,
    ipc,
    NULL,
    &err);

  if (ipc->reg_id == 0)
    {
      g_warning ("Failed to register D-Bus object %s: %s",
                 SM_DBUS_PATH, err != NULL ? err->message : "unknown error");
      g_clear_error (&err);
    }
}

static void
on_name_lost (GDBusConnection *connection,
              const gchar     *name,
              gpointer         user_data)
{
  StartIpc *ipc = user_data;
  (void) connection;

  if (ipc->reg_id != 0 && ipc->connection != NULL)
    {
      g_dbus_connection_unregister_object (ipc->connection, ipc->reg_id);
      ipc->reg_id = 0;
    }
  g_debug ("D-Bus name %s not acquired or lost", name);
}

StartIpc *
start_ipc_new (StartIpcActionFunc on_open,
               StartIpcActionFunc on_close,
               StartIpcActionFunc on_toggle,
               gpointer           user_data)
{
  StartIpc *ipc = g_new0 (StartIpc, 1);
  GError *err = NULL;

  ipc->on_open   = on_open;
  ipc->on_close  = on_close;
  ipc->on_toggle = on_toggle;
  ipc->user_data = user_data;

  ipc->introspection = g_dbus_node_info_new_for_xml (INTROSPECTION_XML, &err);
  if (ipc->introspection == NULL)
    {
      g_warning ("Failed to parse D-Bus introspection XML: %s",
                 err != NULL ? err->message : "unknown error");
      g_clear_error (&err);
      return ipc;
    }

  ipc->owner_id = g_bus_own_name (G_BUS_TYPE_SESSION,
                                  SM_DBUS_NAME,
                                  G_BUS_NAME_OWNER_FLAGS_NONE,
                                  on_bus_acquired,
                                  NULL,
                                  on_name_lost,
                                  ipc,
                                  NULL);
  return ipc;
}

void
start_ipc_free (StartIpc *ipc)
{
  if (ipc == NULL)
    return;

  if (ipc->reg_id != 0 && ipc->connection != NULL)
    {
      g_dbus_connection_unregister_object (ipc->connection, ipc->reg_id);
      ipc->reg_id = 0;
    }
  if (ipc->owner_id != 0)
    {
      g_bus_unown_name (ipc->owner_id);
      ipc->owner_id = 0;
    }
  if (ipc->connection != NULL)
    g_object_unref (ipc->connection);
  if (ipc->introspection != NULL)
    g_dbus_node_info_unref (ipc->introspection);
  g_free (ipc);
}
