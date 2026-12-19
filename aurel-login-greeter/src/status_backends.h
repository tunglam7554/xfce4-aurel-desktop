#pragma once
#include <glib.h>

/* icon_name == NULL means "service/hardware not available". */
typedef void (*StatusIconCb)(const char *icon_name, gpointer user_data);

/* NetworkManager over the system bus (state, wired/wifi, signal strength). */
void net_status_start(StatusIconCb cb, gpointer ud);

/* BlueZ over the system bus (adapter powered / device connected). */
void bt_status_start(StatusIconCb cb, gpointer ud);

/* PulseAudio / PipeWire-pulse via libpulse (default sink volume + mute). */
void vol_status_start(gboolean autospawn, StatusIconCb cb, gpointer ud);
