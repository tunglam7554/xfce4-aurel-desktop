#pragma once
#include <glib.h>

#define _(s) (s) /* TODO: gettext */

typedef struct {
    char    *background;              /* wallpaper path (already blurred if you want blur) */
    int      avatar_size;
    char    *gtk_theme;               /* greeter runs as user 'lightdm': set these to match the desktop */
    char    *icon_theme;
    char    *font;
    char    *cursor_theme;
    int      cursor_size;
    int      panel_height;            /* must equal the desktop panel height */
    int      icon_size;               /* must equal the panel icon size */
    int      slot_width;              /* width of one panel plugin slot */
    int      right_padding;           /* gap between last item and screen edge */
    gboolean reserve_clipboard_slot;  /* keep an empty slot where the desktop shows the clipboard icon */
    gboolean keep_unavailable_slots;  /* wifi/bt/volume missing -> keep blank slot (true) or collapse it (false) */
    gboolean pulse_autospawn;         /* let libpulse start a PulseAudio for user 'lightdm' */
    char    *clock_format;            /* GDateTime format */
    char    *config_path;
    gboolean config_loaded;
    char    *datadir;                 /* where greeter.css lives */
} GreeterConfig;

GreeterConfig *config_load(void);
