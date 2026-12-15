#ifndef SM_SESSION_H
#define SM_SESSION_H
#include <glib.h>

gboolean session_is_available (void);
gboolean session_logout (GError **error);
gboolean session_shutdown (GError **error);
gboolean session_sleep (GError **error);
gboolean session_restart (GError **error);
gboolean session_switch_user (GError **error);

#endif
