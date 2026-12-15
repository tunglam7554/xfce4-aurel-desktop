#ifndef CC_TILE_H
#define CC_TILE_H

#include <gtk/gtk.h>
#include "core/service.h"

#define CC_TILE_WIDTH  176
#define CC_TILE_HEIGHT 64
#define CC_ICON_SIZE   24

G_BEGIN_DECLS
/* Creates a toggle tile bound to `service` (it listens to the service's
 * changed callback until the tile is destroyed). */
GtkWidget *cc_tile_new (CcService *service);
G_END_DECLS
#endif
