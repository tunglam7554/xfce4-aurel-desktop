/* core/service.h - generic Quick Settings service interface.
 *
 * A "service" is one toggle (Wi-Fi, Bluetooth, ...). It owns its own system
 * integration, publishes state through cc_service_update() and is toggled via
 * ->toggle(). The UI never talks to D-Bus directly, so adding a new Quick
 * Setting = one new file in services/ + one line in services/registry.c.
 */
#ifndef CC_SERVICE_H
#define CC_SERVICE_H

#include <glib.h>

G_BEGIN_DECLS

typedef enum {
  CC_AVAIL_UNKNOWN,      /* still probing the system */
  CC_AVAIL_AVAILABLE,
  CC_AVAIL_UNAVAILABLE   /* unsupported / service missing: tile is disabled */
} CcAvailability;

typedef struct _CcService CcService;
typedef void (*CcServiceChanged) (CcService *service, gpointer user_data);

struct _CcService {
  /* static description */
  const gchar *id;
  const gchar *label;
  const gchar *icon_on;
  const gchar *icon_off;

  /* dynamic state (only modify through the cc_service_* helpers) */
  CcAvailability availability;
  gboolean       enabled;
  gboolean       busy;
  gchar         *reason;   /* why unavailable (tooltip) */
  gchar         *error;    /* last failed operation (tooltip) */
  gchar         *detail;   /* optional state shown as the tile subtitle */

  /* listener, set by the UI */
  CcServiceChanged changed_cb;
  gpointer         changed_data;

  /* virtual methods */
  void (*start)    (CcService *service);   /* begin probing / watching     */
  void (*toggle)   (CcService *service);   /* flip the real system state   */
  void (*finalize) (CcService *service);   /* stop watching, free ->priv   */

  gpointer priv;
};

void cc_service_update    (CcService *s, CcAvailability avail, gboolean enabled,
                           const gchar *reason);
void cc_service_set_busy  (CcService *s, gboolean busy);
void cc_service_set_error (CcService *s, const gchar *error);
void cc_service_set_detail(CcService *s, const gchar *detail);
void cc_service_free      (CcService *s);

G_END_DECLS
#endif
