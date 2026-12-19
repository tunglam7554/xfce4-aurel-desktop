#include "services/services.h"

/* To add a Quick Setting: write services/<name>.c returning a CcService and
 * add one line here. Nothing in ui/ or plugin/ needs to change. */
void
cc_register_default_services (CcManager *m)
{
  cc_manager_add (m, cc_wifi_service_new ());
  cc_manager_add (m, cc_bluetooth_service_new ());
  cc_manager_add (m, cc_nightlight_service_new ());
  cc_manager_add (m, cc_dnd_service_new ());
  cc_manager_add (m, cc_vpn_service_new ());
  cc_manager_add (m, cc_power_profile_service_new ());
}
