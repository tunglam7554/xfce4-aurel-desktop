/*
 * BtClient: talks to BlueZ over the system bus (GDBus, no shell commands).
 * It uses a GDBusObjectManagerClient on org.bluez, which handles
 * InterfacesAdded / InterfacesRemoved / PropertiesChanged and name-owner changes
 * (bluetoothd restarts) for us, and keeps a cache of all properties.
 */
#ifndef BT_CLIENT_H
#define BT_CLIENT_H

#include <gio/gio.h>

G_BEGIN_DECLS

typedef enum {
  BT_AVAILABILITY_NO_SERVICE,   /* org.bluez is not on the bus */
  BT_AVAILABILITY_NO_ADAPTER,   /* service present, no Adapter1 object */
  BT_AVAILABILITY_READY
} BtAvailability;

typedef enum {
  BT_DEVICE_OP_NONE,
  BT_DEVICE_OP_CONNECTING,
  BT_DEVICE_OP_DISCONNECTING,
  BT_DEVICE_OP_PAIRING,
  BT_DEVICE_OP_FAILED
} BtDeviceOp;

/* Snapshot of a Device1 object. Owned by the client; do not free. */
typedef struct {
  gchar      *path;       /* D-Bus object path: unique identity */
  gchar      *address;
  gchar      *name;       /* Alias (falls back to address) */
  gchar      *icon;       /* BlueZ "Icon" hint, e.g. "audio-headphones" */
  gboolean    has_name;   /* BlueZ reported a real Name */
  gboolean    paired;
  gboolean    trusted;
  gboolean    connected;
  gboolean    has_rssi;
  gint        rssi;
  BtDeviceOp  op;
  gchar      *error;      /* set while op == FAILED */
} BtDevice;

#define BT_TYPE_CLIENT (bt_client_get_type ())
G_DECLARE_FINAL_TYPE (BtClient, bt_client, BT, CLIENT, GObject)

/*
 * Signals:
 *   adapter-changed ()                 availability / Powered / Discovering / busy flags
 *   device-added    (const BtDevice*)
 *   device-changed  (const BtDevice*)
 *   device-removed  (const gchar *path)
 *   error           (const gchar *message)   user-presentable
 */
BtClient       *bt_client_new               (void);
void            bt_client_shutdown          (BtClient *self);   /* cancel everything; call before last unref */

BtAvailability  bt_client_get_availability  (BtClient *self);
gboolean        bt_client_get_powered       (BtClient *self);
gboolean        bt_client_get_discovering   (BtClient *self);   /* adapter-wide (any client) */
gboolean        bt_client_is_scanning_by_us (BtClient *self);   /* our own discovery session */
gboolean        bt_client_is_power_busy     (BtClient *self);
const gchar    *bt_client_get_adapter_alias (BtClient *self);

GList          *bt_client_get_devices       (BtClient *self);   /* free list only */
const BtDevice *bt_client_get_device        (BtClient *self, const gchar *path);

void            bt_client_set_powered       (BtClient *self, gboolean on);
void            bt_client_start_discovery   (BtClient *self);
void            bt_client_stop_discovery    (BtClient *self);   /* stops only OUR session */
void            bt_client_connect_device    (BtClient *self, const gchar *path);  /* pairs first if needed */
void            bt_client_disconnect_device (BtClient *self, const gchar *path);
void            bt_client_pair_device       (BtClient *self, const gchar *path);

G_END_DECLS

#endif
