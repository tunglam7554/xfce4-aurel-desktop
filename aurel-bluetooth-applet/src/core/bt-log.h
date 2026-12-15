/* Logging: run the panel with G_MESSAGES_DEBUG=xfce4-bluetooth-applet to see bt_debug(). */
#ifndef BT_LOG_H
#define BT_LOG_H

#include <glib.h>

#ifndef G_LOG_DOMAIN
#define G_LOG_DOMAIN "xfce4-bluetooth-applet"
#endif

#define bt_debug(...)   g_debug(__VA_ARGS__)
#define bt_info(...)    g_message(__VA_ARGS__)
#define bt_warn(...)    g_warning(__VA_ARGS__)

#endif
