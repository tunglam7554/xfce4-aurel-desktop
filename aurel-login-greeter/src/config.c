#include "config.h"

#ifndef DATADIR
#define DATADIR "/usr/share/aurel-login-greeter"
#endif
#ifndef SYSCONFDIR
#define SYSCONFDIR "/etc"
#endif

static int get_int(GKeyFile *kf, const char *g, const char *k, int def)
{
    GError *e = NULL;
    int v = g_key_file_get_integer(kf, g, k, &e);
    if (e) { g_error_free(e); return def; }
    return v;
}

static gboolean get_bool(GKeyFile *kf, const char *g, const char *k, gboolean def)
{
    GError *e = NULL;
    gboolean v = g_key_file_get_boolean(kf, g, k, &e);
    if (e) { g_error_free(e); return def; }
    return v;
}

static char *get_str(GKeyFile *kf, const char *g, const char *k, const char *def)
{
    char *v = g_key_file_get_string(kf, g, k, NULL);
    return v ? v : g_strdup(def);
}

GreeterConfig *config_load(void)
{
    GreeterConfig *c = g_new0(GreeterConfig, 1);
    const char *path = g_getenv("AUREL_LOGIN_GREETER_CONF");
    const char *data = g_getenv("AUREL_LOGIN_GREETER_DATADIR");
    if (!path) path = SYSCONFDIR "/aurel-login-greeter/greeter.conf";

    GKeyFile *kf = g_key_file_new();
    c->config_path = g_strdup(path);
    c->config_loaded = g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL);

    c->background   = get_str (kf, "greeter", "background", "");
    c->avatar_size  = get_int (kf, "greeter", "avatar_size", 96);
    c->gtk_theme    = get_str (kf, "greeter", "theme", "");
    c->icon_theme   = get_str (kf, "greeter", "icon_theme", "");
    c->font         = get_str (kf, "greeter", "font", "");
    c->cursor_theme = get_str (kf, "greeter", "cursor_theme", "");
    c->cursor_size  = get_int (kf, "greeter", "cursor_size", 0);

    c->panel_height = get_int (kf, "panel", "height", 48);
    c->icon_size    = get_int (kf, "panel", "icon_size", 16);
    c->slot_width   = get_int (kf, "panel", "slot_width", 46);
    c->right_padding = get_int(kf, "panel", "right_padding", 0);
    c->reserve_clipboard_slot = get_bool(kf, "panel", "reserve_clipboard_slot", TRUE);
    c->keep_unavailable_slots = get_bool(kf, "panel", "keep_unavailable_slots", TRUE);
    c->pulse_autospawn = get_bool(kf, "panel", "pulse_autospawn", FALSE);
    c->clock_format = get_str (kf, "panel", "clock_format", "%a, %b %d  %H:%M");

    c->datadir = g_strdup(data ? data : DATADIR);
    g_key_file_free(kf);
    return c;
}
