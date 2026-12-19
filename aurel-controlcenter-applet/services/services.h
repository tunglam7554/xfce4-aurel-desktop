/* services/services.h - factories for the built-in Quick Settings. */
#ifndef CC_SERVICES_H
#define CC_SERVICES_H

#include "core/manager.h"

G_BEGIN_DECLS

CcService *cc_wifi_service_new      (void);   /* NetworkManager D-Bus */
CcService *cc_bluetooth_service_new (void);   /* BlueZ D-Bus          */
CcService *cc_nightlight_service_new(void);   /* redshift / gammastep */
CcService *cc_dnd_service_new       (void);   /* xfce4-notifyd / dunst */
CcService *cc_vpn_service_new       (void);   /* NetworkManager VPN     */
CcService *cc_power_profile_service_new (void); /* power-profiles-daemon */

/* Registers every built-in service, in tile order. */
void cc_register_default_services (CcManager *m);

G_END_DECLS
#endif
