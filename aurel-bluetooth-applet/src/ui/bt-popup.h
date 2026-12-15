/* Fixed-size Bluetooth popup: header + scrollable device list + footer. */
#ifndef BT_POPUP_H
#define BT_POPUP_H

#include <gtk/gtk.h>
#include "../bluetooth/bt-client.h"

G_BEGIN_DECLS

typedef struct _BtPopup BtPopup;

BtPopup   *bt_popup_new        (BtClient *client);
void       bt_popup_free       (BtPopup *popup);
GtkWidget *bt_popup_get_window (BtPopup *popup);

G_END_DECLS

#endif
