#include <stdlib.h>
#include <string.h>
#include "status_bar.h"
#include "status_backends.h"

typedef struct {
    GreeterConfig *cfg;
    GtkWidget     *box;    /* fixed-size slot */
    GtkWidget     *img;
    gboolean       keep;   /* keep an empty slot when the icon is unavailable */
    const char    *name;   /* for debug logs */
} Slot;

typedef struct {
    GreeterConfig *cfg;
    GtkWidget     *clock;
    Slot          *battery;
    char          *last_clock;
    char          *last_battery;
} StatusBar;

/* ---------- slots ---------- */
static void slot_set_icon(Slot *s, const char *icon)
{
    if (icon) {
        gtk_image_set_from_icon_name(GTK_IMAGE(s->img), icon, GTK_ICON_SIZE_MENU);
        gtk_image_set_pixel_size(GTK_IMAGE(s->img), s->cfg->icon_size);
        gtk_widget_show(s->img);
        gtk_widget_show(s->box);
    } else if (s->keep) {
        gtk_widget_hide(s->img);   /* box keeps its width -> neighbours do not move */
        gtk_widget_show(s->box);
    } else {
        gtk_widget_hide(s->box);
    }
}

static Slot *slot_new(GreeterConfig *cfg, gboolean keep)
{
    Slot *s = g_new0(Slot, 1);
    s->cfg = cfg;
    s->keep = keep;
    s->box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_size_request(s->box, cfg->slot_width, cfg->panel_height);
    gtk_widget_set_no_show_all(s->box, TRUE);

    s->img = gtk_image_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(s->img), "status-icon");
    gtk_widget_set_halign(s->img, GTK_ALIGN_CENTER);
    gtk_widget_set_hexpand(s->img, TRUE);
    gtk_widget_set_no_show_all(s->img, TRUE);
    gtk_box_pack_start(GTK_BOX(s->box), s->img, TRUE, TRUE, 0);

    slot_set_icon(s, NULL);   /* blank until a backend reports */
    return s;
}

static void on_backend_icon(const char *icon, gpointer ud)
{
    Slot *s = ud;
    g_debug("status[%s] -> %s", s->name, icon ? icon : "(unavailable)");
    slot_set_icon(s, icon);
}

/* ---------- clock ---------- */
static gboolean clock_tick(gpointer ud)
{
    StatusBar *sb = ud;
    GDateTime *now = g_date_time_new_now_local();
    char *txt = g_date_time_format(now, sb->cfg->clock_format);
    g_date_time_unref(now);
    if (g_strcmp0(txt, sb->last_clock) != 0) {
        gtk_label_set_text(GTK_LABEL(sb->clock), txt);
        g_free(sb->last_clock);
        sb->last_clock = txt;
    } else {
        g_free(txt);
    }
    return G_SOURCE_CONTINUE;
}

/* ---------- battery (sysfs, no extra deps) ---------- */
static char *read_attr(const char *dir, const char *attr)
{
    char *path = g_build_filename(dir, attr, NULL), *out = NULL;
    if (g_file_get_contents(path, &out, NULL, NULL)) g_strstrip(out);
    g_free(path);
    return out;
}

static const char *power_base(void)
{
    const char *d = g_getenv("AUREL_LOGIN_GREETER_POWER_DIR");   /* testing hook */
    return d ? d : "/sys/class/power_supply";
}

static char *find_battery(void)
{
    GDir *d = g_dir_open(power_base(), 0, NULL);
    if (!d) return NULL;
    char *found = NULL;
    const char *n;
    while (!found && (n = g_dir_read_name(d)))
        if (g_str_has_prefix(n, "BAT"))
            found = g_build_filename(power_base(), n, NULL);
    g_dir_close(d);
    return found;
}

/* TRUE if any mains adapter reports online=1 (AC*, ADP*, ...) */
static gboolean ac_online(void)
{
    GDir *d = g_dir_open(power_base(), 0, NULL);
    if (!d) return FALSE;
    gboolean on = FALSE;
    const char *n;
    while (!on && (n = g_dir_read_name(d))) {
        char *dir = g_build_filename(power_base(), n, NULL);
        char *type = read_attr(dir, "type"), *online = read_attr(dir, "online");
        on = type && online && g_ascii_strcasecmp(type, "Mains") == 0 && atoi(online) == 1;
        g_free(type); g_free(online); g_free(dir);
    }
    g_dir_close(d);
    return on;
}

static gboolean battery_tick(gpointer ud)
{
    StatusBar *sb = ud;
    char *dir = find_battery();
    if (!dir) {
        if (sb->last_battery) { g_free(sb->last_battery); sb->last_battery = NULL; }
        slot_set_icon(sb->battery, NULL);
        return G_SOURCE_CONTINUE;
    }

    char *cap = read_attr(dir, "capacity"), *st = read_attr(dir, "status");
    int level = cap ? CLAMP(atoi(cap), 0, 100) : 0;
    level = (level + 5) / 10 * 10;
    if (level > 100) level = 100;

    /* "Charging" is the normal case; some firmwares report "Unknown" while plugged in. */
    gboolean charging = st && (strcmp(st, "Charging") == 0 || (strcmp(st, "Unknown") == 0 && ac_online()));
    gboolean full = st && strcmp(st, "Full") == 0;

    char *name = full ? g_strdup("battery-level-100-charged-symbolic")
                      : g_strdup_printf("battery-level-%d%s-symbolic", level, charging ? "-charging" : "");
    /* theme without the charging variant: fall back to the plain level icon */
    if (charging && !gtk_icon_theme_has_icon(gtk_icon_theme_get_default(), name)) {
        g_free(name);
        name = g_strdup_printf("battery-level-%d-symbolic", level);
    }

    if (g_strcmp0(name, sb->last_battery) != 0) {
        g_debug("battery: status=%s capacity=%s -> %s", st ? st : "?", cap ? cap : "?", name);
        slot_set_icon(sb->battery, name);
        g_free(sb->last_battery);
        sb->last_battery = name;
    } else {
        g_free(name);
    }

    g_free(cap); g_free(st); g_free(dir);
    return G_SOURCE_CONTINUE;
}

/* ---------- build ---------- */
GtkWidget *status_bar_new(GreeterConfig *cfg)
{
    StatusBar *sb = g_new0(StatusBar, 1);
    sb->cfg = cfg;

    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(bar), "status-bar");
    gtk_widget_set_size_request(bar, -1, cfg->panel_height);
    gtk_widget_set_margin_end(bar, cfg->right_padding);
    gtk_widget_set_halign(bar, GTK_ALIGN_END);
    gtk_widget_set_valign(bar, GTK_ALIGN_START);   /* top edge */

    /* Empty slot where the desktop shows the clipboard icon, so every other
     * icon stays at the same x position after login. */
    if (cfg->reserve_clipboard_slot) {
        Slot *clip = slot_new(cfg, TRUE);
        gtk_box_pack_start(GTK_BOX(bar), clip->box, FALSE, FALSE, 0);
    }

    Slot *wifi = slot_new(cfg, cfg->keep_unavailable_slots);
    Slot *bt   = slot_new(cfg, cfg->keep_unavailable_slots);
    Slot *vol  = slot_new(cfg, cfg->keep_unavailable_slots);
    wifi->name = "wifi"; bt->name = "bluetooth"; vol->name = "volume";
    sb->battery = slot_new(cfg, FALSE);          /* no battery (desktop PC) -> no slot */
    gtk_box_pack_start(GTK_BOX(bar), wifi->box, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), bt->box,   FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), vol->box,  FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), sb->battery->box, FALSE, FALSE, 0);

    sb->clock = gtk_label_new("");
    gtk_style_context_add_class(gtk_widget_get_style_context(sb->clock), "status-clock");
    gtk_box_pack_start(GTK_BOX(bar), sb->clock, FALSE, FALSE, 0);

    clock_tick(sb);
    battery_tick(sb);
    g_timeout_add_seconds(1, clock_tick, sb);
    g_timeout_add_seconds(2, battery_tick, sb);   /* sysfs reads are tiny; 2 s makes plug/unplug feel instant */

    net_status_start(on_backend_icon, wifi);
    bt_status_start(on_backend_icon, bt);
    vol_status_start(cfg->pulse_autospawn, on_backend_icon, vol);
    return bar;
}
