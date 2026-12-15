#ifndef SM_IPC_H
#define SM_IPC_H

#include <glib.h>

#define SM_DBUS_NAME  "org.xfce.StartMenuPlugin"
#define SM_DBUS_PATH  "/org/xfce/StartMenuPlugin"
#define SM_DBUS_IFACE "org.xfce.StartMenuPlugin"

typedef struct _StartIpc StartIpc;

typedef void (*StartIpcActionFunc) (gpointer user_data);

StartIpc *start_ipc_new  (StartIpcActionFunc on_open,
                          StartIpcActionFunc on_close,
                          StartIpcActionFunc on_toggle,
                          gpointer           user_data);
void      start_ipc_free (StartIpc *ipc);

#endif
