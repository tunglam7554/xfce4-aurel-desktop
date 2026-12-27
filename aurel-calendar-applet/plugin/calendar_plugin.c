/*
 * Native XFCE4 Panel 2.0 plugin + native GTK3 popup for xfce4-calendar-applet.
 * Displays a live panel clock, native calendar grid, and XFCE4 notification list.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "panel_api.h"
#include "store.h"

enum {
    CAL_ORIENT_HORIZONTAL = 0,
    CAL_ORIENT_VERTICAL = 1
};

enum {
    CAL_RELIEF_NONE = 2,
    CAL_ALIGN_START = 1,
    CAL_ALIGN_CENTER = 3,
    CAL_POLICY_AUTOMATIC = 1,
    CAL_POLICY_NEVER = 2,
    CAL_JUSTIFY_CENTER = 2,
    CAL_STACK_TRANSITION_CROSSFADE = 1,
    CAL_ELLIPSIZE_NONE = 0,
    CAL_ELLIPSIZE_END = 3,
    CAL_WRAP_WORD_CHAR = 2
};

typedef struct {
    PanelApi api;
    void *plugin;
    void *css_provider;

    /* Panel widgets */
    void *panel_btn;
    void *panel_box;
    void *panel_icon;
    void *panel_label;
    void *panel_badge;
    void *panel_badge_icon;
    void *panel_badge_label;
    int panel_badge_count;
    void *open_css_provider;
    struct { double red, green, blue, alpha; } panel_fg; /* panel text colour, read while closed */

    /* Native popup widgets */
    void *popup;
    void *settings_window;
    void *stack;
    void *clock_label;
    void *date_sub_label;
    void *dnd_btn;
    void *dnd_icon;
    void *notifyd_channel;

    /* Calendar view */
    void *month_label;
    void *cal_grid;
    void *lunar_label;
    void *jump_year_spin;

    /* Notification list view */
    void *notify_count_label;
    void *notify_clear_btn;
    void *notify_list_box;

    /* Settings controls */
    void *sw_24h;
    void *sw_sec_popup;
    void *sw_sec_panel;
    void *sw_badge_icon;
    void *wk_mon_btn;
    void *wk_sun_btn;
    void *preset_btns[4];
    void *layout_btns[3];

    /* State */
    AppletSettings settings;
    NotifyList notifications;
    int view_year;
    int view_month;
    int sel_year;
    int sel_month;
    int sel_day;
    int last_today_y;
    int last_today_m;
    int last_today_d;
    int tick_counter;
    int constructed;
    int in_toggle_sync;
    int in_settings_sync;
    int in_dnd_sync;
    guint timer_id;
    guint notification_fade_timer;
    void *notification_fade_cards[MAX_NOTIFICATIONS];
    char notification_fade_ids[MAX_NOTIFICATIONS][128];
    int notification_fade_count;
    int notification_fade_step;
    int notification_fade_clear_all;
} CalendarPlugin;

static gpointer (*g_get_data_fn)(gpointer, const char *) = NULL;

static const char *const MONTH_NAMES[12] = {
    "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"
};

static const char *const MONTH_ABBR[12] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
};

static const char *const PRESET_LABELS[4] = {
    "Fri, Dec 11  21:42",
    "21:42 • Dec 11",
    "2026-12-11 21:42",
    "21:42"
};

static const char *BASE_CSS_FMT =
    "window.cal-popup-window { background-color: transparent; background-image: none; border: none; box-shadow: none; }"
    ".cal-native-frame { border: 1px solid alpha(@theme_fg_color, 0.16); border-radius: %dpx; background-clip: padding-box; background-color: @theme_bg_color; color: @theme_fg_color; }"
    /* same capsule as the control center pill; min size follows the panel icon size */
    "box.cal-panel-badge { padding: 4px 9px; border-radius: 999px; background-color: alpha(currentColor, 0.15); min-width: %dpx; min-height: %dpx; }"
    "button.cal-panel-btn { padding-left: 0; padding-right: 0; min-width: 0; }"
    ".cal-header { padding: 12px 16px 10px 16px; border-bottom: 1px solid alpha(@theme_fg_color, 0.10); }"
    ".cal-clock { font-size: 22px; font-weight: 700; letter-spacing: 0.3px; }"
    ".cal-date-sub { font-size: 11.5px; opacity: 0.72; }"
    ".cal-nav-btn { min-width: 26px; min-height: 26px; padding: 2px 6px; border-radius: 7px; }"
    ".cal-nav-btn:hover { background-color: alpha(@theme_fg_color, 0.08); }"
    ".cal-month-title { font-size: 13.5px; font-weight: 700; }"
    ".cal-weekday { font-size: 11px; font-weight: 700; opacity: 0.58; padding: 4px 0; }"
    ".cal-weeknum { font-size: 10px; opacity: 0.42; min-width: 22px; }"
    ".cal-lunar-date { font-size: 11.5px; opacity: 0.72; padding-top: 2px; }"
    ".cal-day-btn { min-width: 34px; min-height: 32px; padding: 2px; border-radius: 8px; border: 1px solid transparent; font-size: 12.5px; }"
    ".cal-day-btn:hover { background-color: alpha(@theme_fg_color, 0.08); }"
    ".cal-day-btn.weekend { opacity: 0.76; }"
    ".cal-day-btn.other-month { opacity: 0.32; }"
    ".cal-day-btn.selected { border: 1px solid @theme_selected_bg_color; background-color: alpha(@theme_selected_bg_color, 0.16); }"
    ".cal-day-btn.today { background-color: @theme_selected_bg_color; color: @theme_selected_fg_color; border: 1px solid @theme_selected_bg_color; font-weight: 700; opacity: 1.0; }"
    ".cal-notify-pane { border-left: 1px solid alpha(@theme_fg_color, 0.10); padding: 12px 14px; }"
    ".cal-notify-title { font-size: 13px; font-weight: 700; }"
    ".cal-notify-count { font-size: 11px; font-weight: 700; color: @theme_selected_bg_color; background-color: alpha(@theme_selected_bg_color, 0.14); border-radius: 999px; padding: 0; min-width: 20px; min-height: 20px; }"
    ".cal-clear-btn { font-size: 11px; padding: 3px 8px; border-radius: 6px; opacity: 0.85; }"
    ".cal-clear-btn:hover { background-color: alpha(@theme_fg_color, 0.08); opacity: 1.0; }"
    ".cal-notify-card { min-height: 54px; background-color: alpha(@theme_fg_color, 0.045); border: 1px solid alpha(@theme_fg_color, 0.08); border-radius: 8px; padding: 8px 10px; }"
    ".cal-notify-app { font-size: 10.5px; font-weight: 700; opacity: 0.65; }"
    ".cal-notify-time { font-size: 11.5px; opacity: 0.55; }"
    ".cal-notify-summary { font-size: 13.5px; font-weight: 700; }"
    ".cal-notify-body { font-size: 12.5px; opacity: 0.85; }"
    ".cal-dismiss-btn { min-width: 20px; min-height: 20px; padding: 0 4px; border-radius: 6px; opacity: 0.55; }"
    ".cal-dismiss-btn:hover { background-color: alpha(@theme_fg_color, 0.10); opacity: 1.0; }"
    ".cal-expand-btn { min-width: 20px; min-height: 20px; padding: 0 4px; border-radius: 6px; opacity: 0.55; font-size: 11px; }"
    ".cal-expand-btn:hover { background-color: alpha(@theme_fg_color, 0.10); opacity: 1.0; }"
    ".cal-empty-hint { font-size: 12px; opacity: 0.55; padding: 28px 12px; }";

static void refresh_calendar_grid(CalendarPlugin *ctx);
static void refresh_notification_pane(CalendarPlugin *ctx);
static void refresh_panel_and_clock(CalendarPlugin *ctx);
static void sync_dnd_button(CalendarPlugin *ctx);

static void add_css_class(const PanelApi *api, void *widget, const char *cls) {
    void *sc = api->gtk_widget_get_style_context(widget);
    if (sc) {
        api->gtk_style_context_add_class(sc, cls);
    }
}

/* Same look as the control center pill: the badge turns solid in the panel's
 * text colour and its content switches to black or white for contrast. */
static void set_panel_active(CalendarPlugin *ctx, int active) {
    void *button = ctx->api.gtk_widget_get_style_context(ctx->panel_btn);
    void *screen = ctx->api.gdk_screen_get_default();
    ctx->api.gtk_style_context_remove_class(button, "cal-open");
    if (!active || !screen) {
        return;
    }

    int r = (int)(ctx->panel_fg.red * 255 + 0.5);
    int g = (int)(ctx->panel_fg.green * 255 + 0.5);
    int b = (int)(ctx->panel_fg.blue * 255 + 0.5);
    double luma = 0.299 * ctx->panel_fg.red + 0.587 * ctx->panel_fg.green + 0.114 * ctx->panel_fg.blue;
    const char *on_pill = luma > 0.55 ? "#1e1e1e" : "#ffffff";
    char css[1024];
    snprintf(css, sizeof(css),
             /* the capsule replaces the theme's square "checked" background */
             "button.cal-panel-btn.cal-open { background: none; border-color: transparent; box-shadow: none; }"
             "button.cal-panel-btn.cal-open label, button.cal-panel-btn.cal-open image { color: rgb(%d,%d,%d); }"
             "button.cal-panel-btn.cal-open box.cal-panel-badge { background-color: rgba(%d,%d,%d,0.80); }"
             "button.cal-panel-btn.cal-open box.cal-panel-badge label,"
             "button.cal-panel-btn.cal-open box.cal-panel-badge image { color: %s; -gtk-icon-shadow: none; text-shadow: none; }",
             r, g, b, r, g, b, on_pill);
    if (!ctx->open_css_provider) {
        ctx->open_css_provider = ctx->api.gtk_css_provider_new();
        ctx->api.gtk_style_context_add_provider_for_screen(screen, ctx->open_css_provider, 601);
    }
    ctx->api.gtk_css_provider_load_from_data(ctx->open_css_provider, css, -1, NULL);
    ctx->api.gtk_style_context_add_class(button, "cal-open");
}

static void clear_container(const PanelApi *api, void *container) {
    GList *children = api->gtk_container_get_children(container);
    for (GList *it = children; it != NULL; it = it->next) {
        api->gtk_widget_destroy(it->data);
    }
    if (children) {
        api->g_list_free(children);
    }
}

/* Query active GTK3 theme's corner radius (popover.background -> menu.popup -> decoration). */
static int query_style_radius(const PanelApi *api, void *screen, GType wtype, const char *obj_name, const char *cls) {
    void *path = api->gtk_widget_path_new();
    void *sc = api->gtk_style_context_new();
    int radius = 0;
    if (path && sc) {
        api->gtk_widget_path_append_type(path, wtype);
        api->gtk_widget_path_iter_set_object_name(path, -1, obj_name);
        if (cls) {
            api->gtk_widget_path_iter_add_class(path, -1, cls);
        }
        api->gtk_style_context_set_screen(sc, screen);
        api->gtk_style_context_set_path(sc, path);
        api->gtk_style_context_get(sc, 0, "border-radius", &radius, NULL);
    }
    if (sc) api->g_object_unref(sc);
    if (path) api->gtk_widget_path_free(path);
    return radius;
}

static int detect_theme_corner_radius(const PanelApi *api, void *screen) {
    if (!screen) {
        return 8;
    }
    int r = query_style_radius(api, screen, api->gtk_popover_get_type(), "popover", "background");
    if (r <= 0) {
        r = query_style_radius(api, screen, api->gtk_menu_get_type(), "menu", "popup");
    }
    if (r <= 0) {
        r = query_style_radius(api, screen, api->gtk_window_get_type(), "decoration", NULL);
    }
    if (r < 0) r = 0;
    if (r > 24) r = 24;
    return r > 0 ? r : 8;
}

static void apply_theme_css(CalendarPlugin *ctx) {
    void *screen = ctx->api.gdk_screen_get_default();
    if (!screen) {
        return;
    }
    int radius = detect_theme_corner_radius(&ctx->api, screen);
    char css[8192];
    int icon = ctx->api.xfce_panel_plugin_get_icon_size(ctx->plugin);
    if (icon <= 0) icon = 16;
    snprintf(css, sizeof(css), BASE_CSS_FMT, radius, icon, icon);
    if (!ctx->css_provider) {
        ctx->css_provider = ctx->api.gtk_css_provider_new();
        ctx->api.gtk_style_context_add_provider_for_screen(screen, ctx->css_provider, 600);
    }
    ctx->api.gtk_css_provider_load_from_data(ctx->css_provider, css, -1, NULL);
}

static void on_popup_style_updated(void *widget, gpointer data) {
    (void)widget;
    apply_theme_css((CalendarPlugin *)data);
}

/* ---------- Panel & Clock Refresh ---------- */

static void refresh_panel_and_clock(CalendarPlugin *ctx) {
    time_t now_ts = time(NULL);
    struct tm tm_now;
    localtime_r(&now_ts, &tm_now);

    int today_y = tm_now.tm_year + 1900;
    int today_m = tm_now.tm_mon + 1;
    int today_d = tm_now.tm_mday;

    /* Poll even while the popup is open so the panel badge stays current. */
    if (ctx->tick_counter % 3 == 0) {
        store_load_notifications(&ctx->api, &ctx->notifications);
    }
    ctx->tick_counter++;

    /* Panel clock text */
    char panel_fmt[64];
    cal_resolve_panel_strftime(&ctx->settings, panel_fmt, sizeof(panel_fmt));
    char panel_time[128];
    if (strftime(panel_time, sizeof(panel_time), panel_fmt, &tm_now) == 0) {
        strftime(panel_time, sizeof(panel_time), "%a, %b %d  %H:%M", &tm_now);
    }
    char *esc_panel = ctx->api.g_markup_escape_text(panel_time, -1);

    char panel_markup[384];
    snprintf(panel_markup, sizeof(panel_markup), "<span font_features='tnum=1' size='%s'>%s</span>",
             strchr(panel_time, '\n') ? "small" : "medium",
             esc_panel ? esc_panel : panel_time);
    if (esc_panel) {
        ctx->api.g_free(esc_panel);
    }
    ctx->api.gtk_label_set_markup(ctx->panel_label, panel_markup);
    if (!ctx->api.gtk_toggle_button_get_active(ctx->panel_btn)) {
        void *fg_context = ctx->api.gtk_widget_get_style_context(ctx->panel_label);
        ctx->api.gtk_style_context_get_color(
            fg_context, ctx->api.gtk_style_context_get_state(fg_context), &ctx->panel_fg);
    }
    int count = ctx->notifications.count;
    if (ctx->panel_badge_count != count) {
        /* room for two tabular digits so the width never changes; tooltip has the exact count */
        char badge[64];
        snprintf(badge, sizeof(badge), "<span font_features='tnum=1'>%d</span>",
                 count > 99 ? 99 : count);
        ctx->api.gtk_label_set_markup(ctx->panel_badge_label, badge);
        ctx->panel_badge_count = count;
    }

    if (ctx->settings.show_badge_icon) {
        ctx->api.gtk_widget_show(ctx->panel_badge_icon);
    } else {
        ctx->api.gtk_widget_hide(ctx->panel_badge_icon);
    }

    if (ctx->settings.show_panel_icon) {
        ctx->api.gtk_widget_show(ctx->panel_icon);
    } else {
        ctx->api.gtk_widget_hide(ctx->panel_icon);
    }

    /* Panel tooltip */
    char full_date[128];
    strftime(full_date, sizeof(full_date), "%A, %B %-d, %Y", &tm_now);
    char *esc_full = ctx->api.g_markup_escape_text(full_date, -1);
    int iso_wk = cal_iso_week(today_y, today_m, today_d);
    int doy = tm_now.tm_yday + 1;

    char tip[512];
    if (ctx->notifications.count > 0) {
        snprintf(tip, sizeof(tip),
                 "<b>%s</b>\n<small>Week %d (%d) • Day %d</small>\n\n"
                 "<small>%d notification%s (%d unread)</small>\n"
                 "<small>Click to open calendar &amp; notifications</small>",
                 esc_full ? esc_full : full_date, iso_wk, today_y, doy,
                 ctx->notifications.count, ctx->notifications.count == 1 ? "" : "s",
                 ctx->notifications.unread_count);
    } else {
        snprintf(tip, sizeof(tip),
                 "<b>%s</b>\n<small>Week %d (%d) • Day %d</small>\n\n"
                 "<small><i>No notifications</i></small>\n"
                 "<small>Click to open calendar &amp; notifications</small>",
                 esc_full ? esc_full : full_date, iso_wk, today_y, doy);
    }
    if (esc_full) {
        ctx->api.g_free(esc_full);
    }
    ctx->api.gtk_widget_set_tooltip_markup(ctx->panel_btn, tip);

    /* Popup header clock */
    if (ctx->clock_label) {
        const char *pop_fmt = ctx->settings.use_24h
            ? (ctx->settings.show_seconds_popup ? "%H:%M:%S" : "%H:%M")
            : (ctx->settings.show_seconds_popup ? "%-I:%M:%S %p" : "%-I:%M %p");
        char pop_time[64];
        strftime(pop_time, sizeof(pop_time), pop_fmt, &tm_now);
        ctx->api.gtk_label_set_text(ctx->clock_label, pop_time);

        char pop_sub[160];
        snprintf(pop_sub, sizeof(pop_sub), "%s  •  Week %d", full_date, iso_wk);
        ctx->api.gtk_label_set_text(ctx->date_sub_label, pop_sub);
    }

    /* Midnight rollover */
    if (today_y != ctx->last_today_y || today_m != ctx->last_today_m || today_d != ctx->last_today_d) {
        ctx->last_today_y = today_y;
        ctx->last_today_m = today_m;
        ctx->last_today_d = today_d;
        if (ctx->cal_grid && ctx->api.gtk_widget_get_visible(ctx->popup)) {
            refresh_calendar_grid(ctx);
        }
    }
}

static gboolean on_tick(gpointer user_data) {
    refresh_panel_and_clock((CalendarPlugin *)user_data);
    return 1;
}

/* ---------- Calendar Grid Callbacks ---------- */

static void on_day_btn_clicked(void *btn, gpointer user_data) {
    CalendarPlugin *ctx = (CalendarPlugin *)g_get_data_fn(btn, "cal-ctx");
    uintptr_t packed = (uintptr_t)user_data;
    ctx->sel_year = (int)(packed / 10000);
    ctx->sel_month = (int)((packed / 100) % 100);
    ctx->sel_day = (int)(packed % 100);
    ctx->view_year = ctx->sel_year;
    ctx->view_month = ctx->sel_month;
    refresh_calendar_grid(ctx);
}

static void shift_months(CalendarPlugin *ctx, int delta) {
    int total = (ctx->view_year * 12 + (ctx->view_month - 1)) + delta;
    if (total < 1970 * 12) total = 1970 * 12;
    if (total > 2100 * 12 + 11) total = 2100 * 12 + 11;
    ctx->view_year = total / 12;
    ctx->view_month = (total % 12) + 1;
    refresh_calendar_grid(ctx);
}

static void on_prev_year(void *btn, gpointer data) {
    (void)btn;
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    if (ctx->view_year > 1970) ctx->view_year--;
    refresh_calendar_grid(ctx);
}

static void on_next_year(void *btn, gpointer data) {
    (void)btn;
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    if (ctx->view_year < 2100) ctx->view_year++;
    refresh_calendar_grid(ctx);
}

static void on_prev_month(void *btn, gpointer data) {
    (void)btn;
    shift_months((CalendarPlugin *)data, -1);
}

static void on_next_month(void *btn, gpointer data) {
    (void)btn;
    shift_months((CalendarPlugin *)data, 1);
}

static void on_today_clicked(void *btn, gpointer data) {
    (void)btn;
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    time_t now_ts = time(NULL);
    struct tm tm_now;
    localtime_r(&now_ts, &tm_now);
    ctx->view_year = tm_now.tm_year + 1900;
    ctx->view_month = tm_now.tm_mon + 1;
    ctx->sel_year = ctx->view_year;
    ctx->sel_month = ctx->view_month;
    ctx->sel_day = tm_now.tm_mday;
    ctx->api.gtk_stack_set_visible_child_name(ctx->stack, "calendar");
    refresh_calendar_grid(ctx);
}

static void on_open_jump(void *btn, gpointer data) {
    (void)btn;
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    ctx->api.gtk_spin_button_set_value(ctx->jump_year_spin, (double)ctx->view_year);
    ctx->api.gtk_stack_set_visible_child_name(ctx->stack, "jump");
}

static void on_jump_month_picked(void *btn, gpointer data) {
    CalendarPlugin *ctx = (CalendarPlugin *)g_get_data_fn(btn, "cal-ctx");
    int month = (int)(uintptr_t)data;
    ctx->view_year = ctx->api.gtk_spin_button_get_value_as_int(ctx->jump_year_spin);
    ctx->view_month = month;
    ctx->api.gtk_stack_set_visible_child_name(ctx->stack, "calendar");
    refresh_calendar_grid(ctx);
}

static void on_jump_cancel(void *btn, gpointer data) {
    (void)btn;
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    ctx->api.gtk_stack_set_visible_child_name(ctx->stack, "calendar");
}

static void refresh_calendar_grid(CalendarPlugin *ctx) {
    char hdr[64];
    snprintf(hdr, sizeof(hdr), "%s %d", MONTH_NAMES[ctx->view_month - 1], ctx->view_year);
    ctx->api.gtk_label_set_text(ctx->month_label, hdr);

    int lunar_year, lunar_month, lunar_day, is_leap_month;
    if (cal_solar_to_lunar(ctx->sel_year, ctx->sel_month, ctx->sel_day,
                           &lunar_year, &lunar_month, &lunar_day, &is_leap_month)) {
        char lunar[96];
        snprintf(lunar, sizeof(lunar), "Âm lịch: %d/%d/%d%s", lunar_day, lunar_month,
                 lunar_year, is_leap_month ? " (nhuận)" : "");
        ctx->api.gtk_label_set_text(ctx->lunar_label, lunar);
    }

    clear_container(&ctx->api, ctx->cal_grid);

    int col_offset = ctx->settings.show_week_numbers ? 1 : 0;
    if (ctx->settings.show_week_numbers) {
        void *wk_hdr = ctx->api.gtk_label_new("Wk");
        add_css_class(&ctx->api, wk_hdr, "cal-weekday");
        add_css_class(&ctx->api, wk_hdr, "cal-weeknum");
        ctx->api.gtk_grid_attach(ctx->cal_grid, wk_hdr, 0, 0, 1, 1);
    }

    static const char *const days_mon[7] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
    static const char *const days_sun[7] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
    const char *const *day_names = ctx->settings.week_starts_sunday ? days_sun : days_mon;

    for (int c = 0; c < 7; c++) {
        void *lbl = ctx->api.gtk_label_new(day_names[c]);
        add_css_class(&ctx->api, lbl, "cal-weekday");
        ctx->api.gtk_grid_attach(ctx->cal_grid, lbl, col_offset + c, 0, 1, 1);
    }

    time_t now_ts = time(NULL);
    struct tm tm_now;
    localtime_r(&now_ts, &tm_now);
    int today_y = tm_now.tm_year + 1900;
    int today_m = tm_now.tm_mon + 1;
    int today_d = tm_now.tm_mday;

    int mon0 = cal_weekday_mon0(ctx->view_year, ctx->view_month, 1);
    int leading = ctx->settings.week_starts_sunday ? ((mon0 + 1) % 7) : mon0;

    int cur_y = ctx->view_year;
    int cur_m = ctx->view_month;
    int cur_d = 1;
    cal_add_days(&cur_y, &cur_m, &cur_d, -leading);

    for (int r = 0; r < 6; r++) {
        if (ctx->settings.show_week_numbers) {
            int wy = cur_y, wm = cur_m, wd = cur_d;
            if (ctx->settings.week_starts_sunday) {
                cal_add_days(&wy, &wm, &wd, 3);
            }
            char wk_buf[8];
            snprintf(wk_buf, sizeof(wk_buf), "%d", cal_iso_week(wy, wm, wd));
            void *wk_lbl = ctx->api.gtk_label_new(wk_buf);
            add_css_class(&ctx->api, wk_lbl, "cal-weeknum");
            ctx->api.gtk_grid_attach(ctx->cal_grid, wk_lbl, 0, r + 1, 1, 1);
        }

        for (int c = 0; c < 7; c++) {
            char d_buf[8];
            snprintf(d_buf, sizeof(d_buf), "%d", cur_d);
            void *btn = ctx->api.gtk_button_new_with_label(d_buf);
            ctx->api.gtk_button_set_relief(btn, CAL_RELIEF_NONE);
            add_css_class(&ctx->api, btn, "cal-day-btn");

            if (cur_m != ctx->view_month) add_css_class(&ctx->api, btn, "other-month");
            if (cal_weekday_mon0(cur_y, cur_m, cur_d) >= 5) add_css_class(&ctx->api, btn, "weekend");
            if (cur_y == today_y && cur_m == today_m && cur_d == today_d) {
                add_css_class(&ctx->api, btn, "today");
            }
            if (cur_y == ctx->sel_year && cur_m == ctx->sel_month && cur_d == ctx->sel_day) {
                add_css_class(&ctx->api, btn, "selected");
            }

            uintptr_t packed = (uintptr_t)(cur_y * 10000 + cur_m * 100 + cur_d);
            ctx->api.g_object_set_data(btn, "cal-ctx", ctx);
            ctx->api.g_signal_connect_data(btn, "clicked", (GCallback)on_day_btn_clicked, (gpointer)packed, NULL, 0);

            ctx->api.gtk_grid_attach(ctx->cal_grid, btn, col_offset + c, r + 1, 1, 1);
            cal_add_days(&cur_y, &cur_m, &cur_d, 1);
        }
    }

    ctx->api.gtk_widget_show_all(ctx->cal_grid);
}

/* ---------- Notification List Callbacks ---------- */

static void apply_notify_expand_state(const PanelApi *api, void *sum_lbl, void *body_lbl,
                                      void *expand_btn, int expanded) {
    if (expanded) {
        if (sum_lbl) {
            api->gtk_label_set_single_line_mode(sum_lbl, 0);
            api->gtk_label_set_line_wrap(sum_lbl, 1);
            api->gtk_label_set_line_wrap_mode(sum_lbl, CAL_WRAP_WORD_CHAR);
            api->gtk_label_set_ellipsize(sum_lbl, CAL_ELLIPSIZE_NONE);
        }
        if (body_lbl) {
            api->gtk_label_set_line_wrap(body_lbl, 1);
            api->gtk_label_set_line_wrap_mode(body_lbl, CAL_WRAP_WORD_CHAR);
            api->gtk_label_set_lines(body_lbl, -1);
            api->gtk_label_set_ellipsize(body_lbl, CAL_ELLIPSIZE_NONE);
        }
        api->gtk_button_set_label(expand_btn, "▴");
        api->gtk_widget_set_tooltip_text(expand_btn, "Collapse notification");
    } else {
        if (sum_lbl) {
            api->gtk_label_set_single_line_mode(sum_lbl, 1);
            api->gtk_label_set_line_wrap(sum_lbl, 0);
            api->gtk_label_set_ellipsize(sum_lbl, CAL_ELLIPSIZE_END);
        }
        if (body_lbl) {
            api->gtk_label_set_line_wrap(body_lbl, 1);
            api->gtk_label_set_line_wrap_mode(body_lbl, CAL_WRAP_WORD_CHAR);
            api->gtk_label_set_lines(body_lbl, 3);
            api->gtk_label_set_ellipsize(body_lbl, CAL_ELLIPSIZE_END);
        }
        api->gtk_button_set_label(expand_btn, "▾");
        api->gtk_widget_set_tooltip_text(expand_btn, "Show full notification");
    }
}

static void update_notify_expand_visibility(const PanelApi *api, void *expand_btn) {
    int expanded = (int)(intptr_t)g_get_data_fn(expand_btn, "cal-expanded");
    int should_show = expanded;
    if (!should_show) {
        void *sum_lbl = g_get_data_fn(expand_btn, "cal-sum-lbl");
        void *body_lbl = g_get_data_fn(expand_btn, "cal-body-lbl");
        if (sum_lbl) {
            void *layout = api->gtk_label_get_layout(sum_lbl);
            if (layout && api->pango_layout_is_ellipsized(layout)) {
                should_show = 1;
            }
        }
        if (!should_show && body_lbl) {
            void *layout = api->gtk_label_get_layout(body_lbl);
            if (layout && api->pango_layout_is_ellipsized(layout)) {
                should_show = 1;
            }
        }
    }
    gboolean visible = api->gtk_widget_get_visible(expand_btn);
    if (should_show && !visible) {
        api->gtk_widget_show(expand_btn);
    } else if (!should_show && visible) {
        api->gtk_widget_hide(expand_btn);
    }
}

static void on_notify_label_allocate(void *lbl, void *alloc, gpointer data) {
    (void)lbl;
    (void)alloc;
    void *expand_btn = data;
    CalendarPlugin *ctx = (CalendarPlugin *)g_get_data_fn(expand_btn, "cal-ctx");
    update_notify_expand_visibility(&ctx->api, expand_btn);
}

static void on_notify_expand(void *btn, gpointer data) {
    (void)data;
    CalendarPlugin *ctx = (CalendarPlugin *)g_get_data_fn(btn, "cal-ctx");
    void *sum_lbl = g_get_data_fn(btn, "cal-sum-lbl");
    void *body_lbl = g_get_data_fn(btn, "cal-body-lbl");
    int expanded = (int)(intptr_t)g_get_data_fn(btn, "cal-expanded");
    expanded = !expanded;
    ctx->api.g_object_set_data(btn, "cal-expanded", (gpointer)(intptr_t)expanded);
    apply_notify_expand_state(&ctx->api, sum_lbl, body_lbl, btn, expanded);
}

static void schedule_notification_fade(CalendarPlugin *ctx);

static gboolean on_notification_fade_tick(gpointer data) {
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    ctx->notification_fade_step++;
    double opacity = (8.0 - ctx->notification_fade_step) / 8.0;
    int animated_count = ctx->notification_fade_clear_all ? 1 : ctx->notification_fade_count;
    for (int i = 0; i < animated_count; i++) {
        ctx->api.gtk_widget_set_opacity(ctx->notification_fade_cards[i], opacity);
        ctx->api.gtk_widget_set_margin_start(
            ctx->notification_fade_cards[i], ctx->notification_fade_step * 6);
    }

    if (ctx->notification_fade_step < 8) {
        return 1;
    }

    if (ctx->notification_fade_clear_all) {
        ctx->api.gtk_widget_destroy(ctx->notification_fade_cards[0]);
        ctx->notification_fade_count--;
        for (int i = 0; i < ctx->notification_fade_count; i++) {
            ctx->notification_fade_cards[i] = ctx->notification_fade_cards[i + 1];
        }
        ctx->notification_fade_step = 0;
        if (ctx->notification_fade_count > 0) {
            return 1;
        }
    }

    ctx->notification_fade_timer = 0;
    if (ctx->notification_fade_clear_all) {
        store_clear_notifications(&ctx->api);
    } else {
        for (int i = 0; i < ctx->notification_fade_count; i++) {
            store_delete_notification(&ctx->api, ctx->notification_fade_ids[i]);
        }
    }
    ctx->notification_fade_count = 0;
    ctx->notification_fade_clear_all = 0;
    ctx->api.gtk_widget_set_sensitive(ctx->notify_list_box, 1);
    ctx->api.gtk_widget_set_sensitive(ctx->notify_clear_btn, 1);
    store_load_notifications(&ctx->api, &ctx->notifications);
    refresh_notification_pane(ctx);
    refresh_panel_and_clock(ctx);
    return 0;
}

static void start_notification_fade(CalendarPlugin *ctx, void *card, const char *id) {
    if (ctx->notification_fade_timer || !card || !id || !id[0]) {
        return;
    }
    ctx->notification_fade_cards[0] = card;
    snprintf(ctx->notification_fade_ids[0], sizeof(ctx->notification_fade_ids[0]), "%s", id);
    ctx->notification_fade_count = 1;
    ctx->notification_fade_step = 0;
    ctx->notification_fade_clear_all = 0;
    ctx->api.gtk_widget_set_sensitive(ctx->notify_list_box, 0);
    ctx->api.gtk_widget_set_sensitive(ctx->notify_clear_btn, 0);
    schedule_notification_fade(ctx);
}

static void start_clear_all_fade(CalendarPlugin *ctx) {
    if (ctx->notification_fade_timer) {
        return;
    }
    GList *children = ctx->api.gtk_container_get_children(ctx->notify_list_box);
    for (GList *it = children; it && ctx->notification_fade_count < MAX_NOTIFICATIONS; it = it->next) {
        ctx->notification_fade_cards[ctx->notification_fade_count++] = it->data;
    }
    if (children) {
        ctx->api.g_list_free(children);
    }
    if (ctx->notification_fade_count == 0) {
        store_clear_notifications(&ctx->api);
        store_load_notifications(&ctx->api, &ctx->notifications);
        refresh_notification_pane(ctx);
        refresh_panel_and_clock(ctx);
        return;
    }
    ctx->notification_fade_step = 0;
    ctx->notification_fade_clear_all = 1;
    ctx->api.gtk_widget_set_sensitive(ctx->notify_list_box, 0);
    ctx->api.gtk_widget_set_sensitive(ctx->notify_clear_btn, 0);
    schedule_notification_fade(ctx);
}

static void on_notify_dismiss(void *btn, gpointer data) {
    CalendarPlugin *ctx = (CalendarPlugin *)g_get_data_fn(btn, "cal-ctx");
    void *card = g_get_data_fn(btn, "cal-card");
    start_notification_fade(ctx, card, (const char *)data);
}

static void on_notify_clear_all(void *btn, gpointer data) {
    (void)btn;
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    start_clear_all_fade(ctx);
}

static void schedule_notification_fade(CalendarPlugin *ctx) {
    ctx->notification_fade_timer =
        ctx->api.g_timeout_add(25, on_notification_fade_tick, ctx);
    if (ctx->notification_fade_timer == 0) {
        fprintf(stderr, "calendar-applet: failed to schedule notification fade animation\n");
        ctx->notification_fade_count = 0;
        ctx->notification_fade_clear_all = 0;
        ctx->api.gtk_widget_set_sensitive(ctx->notify_list_box, 1);
        ctx->api.gtk_widget_set_sensitive(ctx->notify_clear_btn, 1);
    }
}

static void refresh_notification_pane(CalendarPlugin *ctx) {
    clear_container(&ctx->api, ctx->notify_list_box);

    if (ctx->notifications.count > 0) {
        char cbuf[24];
        snprintf(cbuf, sizeof(cbuf), "%d", ctx->notifications.count);
        ctx->api.gtk_label_set_text(ctx->notify_count_label, cbuf);
        ctx->api.gtk_widget_show(ctx->notify_count_label);
        ctx->api.gtk_widget_set_opacity(ctx->notify_clear_btn, 1.0);
        ctx->api.gtk_widget_set_sensitive(ctx->notify_clear_btn, 1);
    } else {
        ctx->api.gtk_widget_hide(ctx->notify_count_label);
        /* invisible rather than hidden, so the header keeps the button's height */
        ctx->api.gtk_widget_set_opacity(ctx->notify_clear_btn, 0.0);
        ctx->api.gtk_widget_set_sensitive(ctx->notify_clear_btn, 0);
    }

    if (ctx->notifications.count == 0) {
        void *empty = ctx->api.gtk_label_new("No notifications\nRecent desktop notifications will appear here.");
        ctx->api.gtk_label_set_justify(empty, CAL_JUSTIFY_CENTER);
        ctx->api.gtk_label_set_line_wrap(empty, 1);
        add_css_class(&ctx->api, empty, "cal-empty-hint");
        ctx->api.gtk_box_pack_start(ctx->notify_list_box, empty, 0, 0, 0);
        ctx->api.gtk_widget_show_all(ctx->notify_list_box);
        return;
    }

    for (int i = 0; i < ctx->notifications.count; i++) {
        const NotifyItem *it = &ctx->notifications.items[i];

        void *card = ctx->api.gtk_box_new(CAL_ORIENT_HORIZONTAL, 8);
        add_css_class(&ctx->api, card, "cal-notify-card");

        const char *icon_name = "dialog-information-symbolic";
        if (it->icon_id[0] && strchr(it->icon_id, '/') == NULL) {
            icon_name = it->icon_id;
        }
        void *ico = ctx->api.gtk_image_new_from_icon_name(icon_name, 4);
        ctx->api.gtk_image_set_pixel_size(ico, 20);
        ctx->api.gtk_widget_set_valign(ico, CAL_ALIGN_START);
        ctx->api.gtk_box_pack_start(card, ico, 0, 0, 0);

        void *vbox = ctx->api.gtk_box_new(CAL_ORIENT_VERTICAL, 2);

        void *top_row = ctx->api.gtk_box_new(CAL_ORIENT_HORIZONTAL, 6);
        void *sum_lbl = NULL;
        if (it->summary[0]) {
            sum_lbl = ctx->api.gtk_label_new(it->summary);
            ctx->api.gtk_label_set_xalign(sum_lbl, 0.0f);
            ctx->api.gtk_label_set_max_width_chars(sum_lbl, 34);
            add_css_class(&ctx->api, sum_lbl, "cal-notify-summary");
            ctx->api.gtk_box_pack_start(top_row, sum_lbl, 1, 1, 0);
        }

        char tbuf[48];
        cal_format_notify_time(it->timestamp, ctx->settings.use_24h, tbuf, sizeof(tbuf));
        void *time_lbl = ctx->api.gtk_label_new(tbuf);
        ctx->api.gtk_label_set_xalign(time_lbl, 1.0f);
        ctx->api.gtk_widget_set_valign(time_lbl, CAL_ALIGN_START);
        add_css_class(&ctx->api, time_lbl, "cal-notify-time");

        ctx->api.gtk_box_pack_end(top_row, time_lbl, 0, 0, 0);
        ctx->api.gtk_box_pack_start(vbox, top_row, 0, 0, 0);

        void *body_lbl = NULL;
        if (it->body[0]) {
            body_lbl = ctx->api.gtk_label_new(it->body);
            ctx->api.gtk_label_set_xalign(body_lbl, 0.0f);
            ctx->api.gtk_label_set_max_width_chars(body_lbl, 44);
            add_css_class(&ctx->api, body_lbl, "cal-notify-body");
            ctx->api.gtk_box_pack_start(vbox, body_lbl, 0, 0, 0);
        }

        ctx->api.gtk_box_pack_start(card, vbox, 1, 1, 0);

        void *btn_col = ctx->api.gtk_box_new(CAL_ORIENT_VERTICAL, 2);
        ctx->api.gtk_widget_set_valign(btn_col, CAL_ALIGN_START);

        void *del = ctx->api.gtk_button_new_with_label("×");
        ctx->api.gtk_button_set_relief(del, CAL_RELIEF_NONE);
        add_css_class(&ctx->api, del, "cal-dismiss-btn");
        ctx->api.gtk_widget_set_tooltip_text(del, "Dismiss notification");
        ctx->api.g_object_set_data(del, "cal-ctx", ctx);
        ctx->api.g_object_set_data(del, "cal-card", card);
        ctx->api.g_signal_connect_data(del, "clicked", (GCallback)on_notify_dismiss,
                                       ctx->api.g_strdup(it->id), (void *)ctx->api.g_free, 0);
        ctx->api.gtk_box_pack_start(btn_col, del, 0, 0, 0);

        void *expand_btn = ctx->api.gtk_button_new_with_label("▾");
        ctx->api.gtk_button_set_relief(expand_btn, CAL_RELIEF_NONE);
        add_css_class(&ctx->api, expand_btn, "cal-expand-btn");
        ctx->api.g_object_set_data(expand_btn, "cal-ctx", ctx);
        ctx->api.g_object_set_data(expand_btn, "cal-sum-lbl", sum_lbl);
        ctx->api.g_object_set_data(expand_btn, "cal-body-lbl", body_lbl);
        ctx->api.g_object_set_data(expand_btn, "cal-expanded", (gpointer)(intptr_t)0);
        ctx->api.g_signal_connect_data(expand_btn, "clicked", (GCallback)on_notify_expand,
                                       NULL, NULL, 0);
        apply_notify_expand_state(&ctx->api, sum_lbl, body_lbl, expand_btn, 0);
        ctx->api.gtk_widget_set_no_show_all(expand_btn, 1);
        ctx->api.gtk_widget_hide(expand_btn);
        if (sum_lbl) {
            ctx->api.g_signal_connect_data(sum_lbl, "size-allocate",
                                           (GCallback)on_notify_label_allocate,
                                           expand_btn, NULL, 1);
        }
        if (body_lbl) {
            ctx->api.g_signal_connect_data(body_lbl, "size-allocate",
                                           (GCallback)on_notify_label_allocate,
                                           expand_btn, NULL, 1);
        }
        ctx->api.gtk_box_pack_start(btn_col, expand_btn, 0, 0, 0);

        ctx->api.gtk_box_pack_end(card, btn_col, 0, 0, 0);

        ctx->api.gtk_box_pack_start(ctx->notify_list_box, card, 0, 0, 0);
    }

    ctx->api.gtk_widget_show_all(ctx->notify_list_box);
}

/* ---------- Settings View Callbacks ---------- */

static void sync_settings_widgets(CalendarPlugin *ctx) {
    ctx->in_settings_sync = 1;
    ctx->api.gtk_switch_set_active(ctx->sw_24h, ctx->settings.use_24h);
    ctx->api.gtk_switch_set_active(ctx->sw_sec_popup, ctx->settings.show_seconds_popup);
    ctx->api.gtk_switch_set_active(ctx->sw_sec_panel, ctx->settings.show_seconds_panel);
    ctx->api.gtk_switch_set_active(ctx->sw_badge_icon, ctx->settings.show_badge_icon);
    ctx->api.gtk_toggle_button_set_active(ctx->wk_mon_btn, !ctx->settings.week_starts_sunday);
    ctx->api.gtk_toggle_button_set_active(ctx->wk_sun_btn, ctx->settings.week_starts_sunday);
    for (int i = 0; i < 4; i++) {
        ctx->api.gtk_toggle_button_set_active(ctx->preset_btns[i], ctx->settings.panel_preset == i);
    }
    for (int i = 0; i < 3; i++) {
        ctx->api.gtk_toggle_button_set_active(ctx->layout_btns[i], ctx->settings.panel_layout == i);
    }
    ctx->in_settings_sync = 0;
}

static void apply_and_save_settings(CalendarPlugin *ctx) {
    store_save_settings(&ctx->api, &ctx->settings);
    if (ctx->cal_grid) {
        refresh_calendar_grid(ctx);
    }
    refresh_panel_and_clock(ctx);
}

static void on_switch_notify(void *sw, void *pspec, gpointer data) {
    (void)pspec;
    CalendarPlugin *ctx = (CalendarPlugin *)g_get_data_fn(sw, "cal-ctx");
    if (ctx->in_settings_sync) return;
    int val = ctx->api.gtk_switch_get_active(sw) ? 1 : 0;
    int which = (int)(uintptr_t)data;
    switch (which) {
    case 0: ctx->settings.use_24h = val; break;
    case 1: ctx->settings.show_seconds_popup = val; break;
    case 2: ctx->settings.show_seconds_panel = val; break;
    case 3: ctx->settings.show_badge_icon = val; break;
    }
    apply_and_save_settings(ctx);
}

static void on_week_btn_toggled(void *btn, gpointer data) {
    CalendarPlugin *ctx = (CalendarPlugin *)g_get_data_fn(btn, "cal-ctx");
    if (ctx->in_settings_sync) return;
    if (!ctx->api.gtk_toggle_button_get_active(btn)) {
        sync_settings_widgets(ctx);
        return;
    }
    ctx->settings.week_starts_sunday = (int)(uintptr_t)data;
    sync_settings_widgets(ctx);
    apply_and_save_settings(ctx);
}

static void on_preset_toggled(void *btn, gpointer data) {
    CalendarPlugin *ctx = (CalendarPlugin *)g_get_data_fn(btn, "cal-ctx");
    if (ctx->in_settings_sync) return;
    if (!ctx->api.gtk_toggle_button_get_active(btn)) {
        sync_settings_widgets(ctx);
        return;
    }
    ctx->settings.panel_preset = (int)(uintptr_t)data;
    sync_settings_widgets(ctx);
    apply_and_save_settings(ctx);
}

static void on_layout_toggled(void *btn, gpointer data) {
    CalendarPlugin *ctx = (CalendarPlugin *)g_get_data_fn(btn, "cal-ctx");
    if (ctx->in_settings_sync) return;
    if (!ctx->api.gtk_toggle_button_get_active(btn)) {
        sync_settings_widgets(ctx);
        return;
    }
    ctx->settings.panel_layout = (int)(uintptr_t)data;
    sync_settings_widgets(ctx);
    apply_and_save_settings(ctx);
}

static void sync_dnd_button(CalendarPlugin *ctx) {
    if (!ctx->dnd_btn || !ctx->notifyd_channel) {
        return;
    }

    gboolean enabled = ctx->api.xfconf_channel_get_bool(
        ctx->notifyd_channel, "/do-not-disturb", 0);
    ctx->in_dnd_sync = 1;
    ctx->api.gtk_toggle_button_set_active(ctx->dnd_btn, enabled);
    ctx->api.gtk_image_set_from_icon_name(
        ctx->dnd_icon,
        enabled ? "notification-disabled-symbolic" : "notification-symbolic",
        4);
    ctx->api.gtk_widget_set_tooltip_text(
        ctx->dnd_btn, enabled ? "Do Not Disturb is on" : "Do Not Disturb is off");
    ctx->in_dnd_sync = 0;
}

static void on_dnd_toggled(void *btn, gpointer data) {
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    if (ctx->in_dnd_sync || !ctx->notifyd_channel) {
        return;
    }

    gboolean enabled = ctx->api.gtk_toggle_button_get_active(btn);
    if (!ctx->api.xfconf_channel_set_bool(
            ctx->notifyd_channel, "/do-not-disturb", enabled)) {
        fprintf(stderr, "calendar-applet: failed to update XFCE Do Not Disturb setting\n");
    }
    sync_dnd_button(ctx);
}

static void on_dnd_setting_changed(void *channel, const char *property, void *value, gpointer data) {
    (void)channel;
    (void)property;
    (void)value;
    sync_dnd_button((CalendarPlugin *)data);
}

/* ---------- Popup UI Builder ---------- */

static void add_switch_row(CalendarPlugin *ctx, void *parent, const char *label, int which, void **out_sw) {
    void *row = ctx->api.gtk_box_new(CAL_ORIENT_HORIZONTAL, 10);
    void *lbl = ctx->api.gtk_label_new(label);
    ctx->api.gtk_label_set_xalign(lbl, 0.0f);
    void *sw = ctx->api.gtk_switch_new();
    ctx->api.g_object_set_data(sw, "cal-ctx", ctx);
    ctx->api.g_signal_connect_data(sw, "notify::active", (GCallback)on_switch_notify,
                                   (gpointer)(uintptr_t)which, NULL, 0);
    ctx->api.gtk_box_pack_start(row, lbl, 1, 1, 0);
    ctx->api.gtk_box_pack_end(row, sw, 0, 0, 0);
    ctx->api.gtk_box_pack_start(parent, row, 0, 0, 0);
    *out_sw = sw;
}

static void build_popup_window(CalendarPlugin *ctx) {
    ctx->popup = ctx->api.gtk_window_new(0); /* GTK_WINDOW_TOPLEVEL */
    ctx->api.gtk_window_set_title(ctx->popup, "Calendar Applet");
    /* Match the Bluetooth applet popup height (360 x 480). */
    ctx->api.gtk_widget_set_size_request(ctx->popup, -1, 480);

    /* Set RGBA visual before realizing so rounded corners are transparent on X11 */
    void *screen = ctx->api.gdk_screen_get_default();
    if (screen) {
        void *rgba = ctx->api.gdk_screen_get_rgba_visual(screen);
        if (rgba) {
            ctx->api.gtk_widget_set_visual(ctx->popup, rgba);
        }
    }
    add_css_class(&ctx->api, ctx->popup, "cal-popup-window");
    ctx->api.g_signal_connect_data(ctx->popup, "style-updated", (GCallback)on_popup_style_updated, ctx, NULL, 0);

    void *root = ctx->api.gtk_box_new(CAL_ORIENT_VERTICAL, 0);
    add_css_class(&ctx->api, root, "cal-native-frame");
    ctx->api.gtk_container_add(ctx->popup, root);

    /* Header */
    void *header = ctx->api.gtk_box_new(CAL_ORIENT_HORIZONTAL, 12);
    add_css_class(&ctx->api, header, "cal-header");

    void *cbox = ctx->api.gtk_box_new(CAL_ORIENT_VERTICAL, 2);
    ctx->clock_label = ctx->api.gtk_label_new("");
    ctx->api.gtk_label_set_xalign(ctx->clock_label, 0.0f);
    add_css_class(&ctx->api, ctx->clock_label, "cal-clock");
    ctx->date_sub_label = ctx->api.gtk_label_new("");
    ctx->api.gtk_label_set_xalign(ctx->date_sub_label, 0.0f);
    add_css_class(&ctx->api, ctx->date_sub_label, "cal-date-sub");
    ctx->api.gtk_box_pack_start(cbox, ctx->clock_label, 0, 0, 0);
    ctx->api.gtk_box_pack_start(cbox, ctx->date_sub_label, 0, 0, 0);
    ctx->api.gtk_box_pack_start(header, cbox, 1, 1, 0);

    void *actions = ctx->api.gtk_box_new(CAL_ORIENT_HORIZONTAL, 6);
    ctx->api.gtk_widget_set_valign(actions, CAL_ALIGN_CENTER);

    void *today_btn = ctx->api.gtk_button_new_with_label("Today");
    ctx->api.gtk_widget_set_tooltip_text(today_btn, "Jump to today");
    ctx->api.g_signal_connect_data(today_btn, "clicked", (GCallback)on_today_clicked, ctx, NULL, 0);
    ctx->api.gtk_box_pack_start(actions, today_btn, 0, 0, 0);

    ctx->dnd_btn = ctx->api.gtk_toggle_button_new();
    ctx->dnd_icon = ctx->api.gtk_image_new_from_icon_name("notification-symbolic", 4);
    ctx->api.gtk_container_add(ctx->dnd_btn, ctx->dnd_icon);
    ctx->api.g_signal_connect_data(ctx->dnd_btn, "toggled", (GCallback)on_dnd_toggled, ctx, NULL, 0);
    ctx->api.gtk_box_pack_start(actions, ctx->dnd_btn, 0, 0, 0);

    ctx->api.gtk_box_pack_end(header, actions, 0, 0, 0);
    ctx->api.gtk_box_pack_start(root, header, 0, 0, 0);

    /* Stack */
    ctx->stack = ctx->api.gtk_stack_new();
    ctx->api.gtk_stack_set_transition_type(ctx->stack, CAL_STACK_TRANSITION_CROSSFADE);
    ctx->api.gtk_stack_set_vhomogeneous(ctx->stack, 1);
    ctx->api.gtk_stack_set_hhomogeneous(ctx->stack, 1);
    ctx->api.gtk_box_pack_start(root, ctx->stack, 1, 1, 0);

    /* Page 1: Calendar + Notification List */
    void *cal_page = ctx->api.gtk_box_new(CAL_ORIENT_HORIZONTAL, 0);

    void *left_col = ctx->api.gtk_box_new(CAL_ORIENT_VERTICAL, 8);
    ctx->api.gtk_container_set_border_width(left_col, 12);
    ctx->api.gtk_widget_set_valign(left_col, CAL_ALIGN_START);

    void *nav = ctx->api.gtk_box_new(CAL_ORIENT_HORIZONTAL, 2);
    void *b_py = ctx->api.gtk_button_new_with_label("«");
    void *b_pm = ctx->api.gtk_button_new_with_label("‹");
    void *b_mo = ctx->api.gtk_button_new();
    void *b_nm = ctx->api.gtk_button_new_with_label("›");
    void *b_ny = ctx->api.gtk_button_new_with_label("»");

    ctx->api.gtk_button_set_relief(b_py, CAL_RELIEF_NONE);
    ctx->api.gtk_button_set_relief(b_pm, CAL_RELIEF_NONE);
    ctx->api.gtk_button_set_relief(b_mo, CAL_RELIEF_NONE);
    ctx->api.gtk_button_set_relief(b_nm, CAL_RELIEF_NONE);
    ctx->api.gtk_button_set_relief(b_ny, CAL_RELIEF_NONE);
    add_css_class(&ctx->api, b_py, "cal-nav-btn");
    add_css_class(&ctx->api, b_pm, "cal-nav-btn");
    add_css_class(&ctx->api, b_mo, "cal-nav-btn");
    add_css_class(&ctx->api, b_nm, "cal-nav-btn");
    add_css_class(&ctx->api, b_ny, "cal-nav-btn");

    ctx->month_label = ctx->api.gtk_label_new("");
    add_css_class(&ctx->api, ctx->month_label, "cal-month-title");
    ctx->api.gtk_container_add(b_mo, ctx->month_label);
    ctx->api.gtk_widget_set_hexpand(b_mo, 1);

    ctx->api.g_signal_connect_data(b_py, "clicked", (GCallback)on_prev_year, ctx, NULL, 0);
    ctx->api.g_signal_connect_data(b_pm, "clicked", (GCallback)on_prev_month, ctx, NULL, 0);
    ctx->api.g_signal_connect_data(b_mo, "clicked", (GCallback)on_open_jump, ctx, NULL, 0);
    ctx->api.g_signal_connect_data(b_nm, "clicked", (GCallback)on_next_month, ctx, NULL, 0);
    ctx->api.g_signal_connect_data(b_ny, "clicked", (GCallback)on_next_year, ctx, NULL, 0);

    ctx->api.gtk_box_pack_start(nav, b_py, 0, 0, 0);
    ctx->api.gtk_box_pack_start(nav, b_pm, 0, 0, 0);
    ctx->api.gtk_box_pack_start(nav, b_mo, 1, 1, 0);
    ctx->api.gtk_box_pack_start(nav, b_nm, 0, 0, 0);
    ctx->api.gtk_box_pack_start(nav, b_ny, 0, 0, 0);
    ctx->api.gtk_box_pack_start(left_col, nav, 0, 0, 0);

    ctx->cal_grid = ctx->api.gtk_grid_new();
    ctx->api.gtk_grid_set_row_spacing(ctx->cal_grid, 3);
    ctx->api.gtk_grid_set_column_spacing(ctx->cal_grid, 3);
    ctx->api.gtk_widget_set_halign(ctx->cal_grid, CAL_ALIGN_CENTER);
    ctx->api.gtk_box_pack_start(left_col, ctx->cal_grid, 0, 0, 0);

    ctx->lunar_label = ctx->api.gtk_label_new("");
    add_css_class(&ctx->api, ctx->lunar_label, "cal-lunar-date");
    ctx->api.gtk_box_pack_start(left_col, ctx->lunar_label, 0, 0, 0);

    ctx->api.gtk_box_pack_start(cal_page, left_col, 0, 0, 0);

    /* Right column: Notification List */
    void *right_col = ctx->api.gtk_box_new(CAL_ORIENT_VERTICAL, 8);
    add_css_class(&ctx->api, right_col, "cal-notify-pane");
    ctx->api.gtk_widget_set_size_request(right_col, 420, 380);

    void *nhdr = ctx->api.gtk_box_new(CAL_ORIENT_HORIZONTAL, 6);
    void *ntitle = ctx->api.gtk_label_new("Notifications");
    ctx->api.gtk_label_set_xalign(ntitle, 0.0f);
    add_css_class(&ctx->api, ntitle, "cal-notify-title");

    ctx->notify_count_label = ctx->api.gtk_label_new("");
    add_css_class(&ctx->api, ctx->notify_count_label, "cal-notify-count");
    /* don't stretch to the header height, or the circle turns into an oval */
    ctx->api.gtk_widget_set_halign(ctx->notify_count_label, CAL_ALIGN_CENTER);
    ctx->api.gtk_widget_set_valign(ctx->notify_count_label, CAL_ALIGN_CENTER);

    ctx->notify_clear_btn = ctx->api.gtk_button_new_with_label("Clear All");
    ctx->api.gtk_button_set_relief(ctx->notify_clear_btn, CAL_RELIEF_NONE);
    add_css_class(&ctx->api, ctx->notify_clear_btn, "cal-clear-btn");
    ctx->api.gtk_widget_set_tooltip_text(ctx->notify_clear_btn, "Clear all notifications");
    ctx->api.g_signal_connect_data(ctx->notify_clear_btn, "clicked", (GCallback)on_notify_clear_all, ctx, NULL, 0);

    ctx->api.gtk_box_pack_start(nhdr, ntitle, 0, 0, 0);
    ctx->api.gtk_box_pack_start(nhdr, ctx->notify_count_label, 0, 0, 0);
    ctx->api.gtk_box_pack_end(nhdr, ctx->notify_clear_btn, 0, 0, 0);
    ctx->api.gtk_box_pack_start(right_col, nhdr, 0, 0, 0);

    void *scroll = ctx->api.gtk_scrolled_window_new(NULL, NULL);
    ctx->api.gtk_scrolled_window_set_policy(scroll, CAL_POLICY_NEVER, CAL_POLICY_AUTOMATIC);
    ctx->api.gtk_widget_set_vexpand(scroll, 1);
    ctx->notify_list_box = ctx->api.gtk_box_new(CAL_ORIENT_VERTICAL, 6);
    ctx->api.gtk_container_set_border_width(ctx->notify_list_box, 2);
    ctx->api.gtk_container_add(scroll, ctx->notify_list_box);
    ctx->api.gtk_box_pack_start(right_col, scroll, 1, 1, 0);

    ctx->api.gtk_box_pack_start(cal_page, right_col, 1, 1, 0);
    ctx->api.gtk_stack_add_named(ctx->stack, cal_page, "calendar");

    /* Page 2: Month / Year Quick Jump */
    void *jump_page = ctx->api.gtk_box_new(CAL_ORIENT_VERTICAL, 12);
    ctx->api.gtk_container_set_border_width(jump_page, 18);

    void *jtitle = ctx->api.gtk_label_new("");
    ctx->api.gtk_label_set_markup(jtitle, "<b>Jump to Month &amp; Year</b>");
    ctx->api.gtk_box_pack_start(jump_page, jtitle, 0, 0, 0);

    void *yrow = ctx->api.gtk_box_new(CAL_ORIENT_HORIZONTAL, 8);
    ctx->api.gtk_widget_set_halign(yrow, CAL_ALIGN_CENTER);
    ctx->api.gtk_box_pack_start(yrow, ctx->api.gtk_label_new("Year:"), 0, 0, 0);
    ctx->jump_year_spin = ctx->api.gtk_spin_button_new_with_range(1970.0, 2100.0, 1.0);
    ctx->api.gtk_box_pack_start(yrow, ctx->jump_year_spin, 0, 0, 0);
    ctx->api.gtk_box_pack_start(jump_page, yrow, 0, 0, 0);

    void *mgrid = ctx->api.gtk_grid_new();
    ctx->api.gtk_grid_set_row_spacing(mgrid, 6);
    ctx->api.gtk_grid_set_column_spacing(mgrid, 6);
    ctx->api.gtk_widget_set_halign(mgrid, CAL_ALIGN_CENTER);
    for (int m = 1; m <= 12; m++) {
        void *mb = ctx->api.gtk_button_new_with_label(MONTH_ABBR[m - 1]);
        ctx->api.gtk_widget_set_size_request(mb, 80, 34);
        ctx->api.g_object_set_data(mb, "cal-ctx", ctx);
        ctx->api.g_signal_connect_data(mb, "clicked", (GCallback)on_jump_month_picked,
                                       (gpointer)(uintptr_t)m, NULL, 0);
        ctx->api.gtk_grid_attach(mgrid, mb, (m - 1) % 4, (m - 1) / 4, 1, 1);
    }
    ctx->api.gtk_box_pack_start(jump_page, mgrid, 1, 0, 0);

    void *jcancel = ctx->api.gtk_button_new_with_label("← Back");
    ctx->api.gtk_widget_set_halign(jcancel, CAL_ALIGN_CENTER);
    ctx->api.g_signal_connect_data(jcancel, "clicked", (GCallback)on_jump_cancel, ctx, NULL, 0);
    ctx->api.gtk_box_pack_end(jump_page, jcancel, 0, 0, 0);
    ctx->api.gtk_stack_add_named(ctx->stack, jump_page, "jump");

    ctx->api.gtk_widget_show_all(root);
    sync_dnd_button(ctx);
}

static void on_settings_window_destroy(void *window, gpointer data) {
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    if (ctx->settings_window == window) {
        ctx->settings_window = NULL;
        ctx->sw_24h = NULL;
        ctx->sw_sec_popup = NULL;
        ctx->sw_sec_panel = NULL;
        ctx->wk_mon_btn = NULL;
        ctx->wk_sun_btn = NULL;
        memset(ctx->preset_btns, 0, sizeof(ctx->preset_btns));
        memset(ctx->layout_btns, 0, sizeof(ctx->layout_btns));
    }
}

static void build_settings_window(CalendarPlugin *ctx) {
    ctx->settings_window = ctx->api.gtk_window_new(0);
    ctx->api.gtk_window_set_title(ctx->settings_window, "Calendar Applet Settings");
    ctx->api.gtk_widget_set_size_request(ctx->settings_window, 420, 360);
    ctx->api.g_signal_connect_data(
        ctx->settings_window, "destroy", (GCallback)on_settings_window_destroy,
        ctx, NULL, 0);

    void *set_scroll = ctx->api.gtk_scrolled_window_new(NULL, NULL);
    ctx->api.gtk_scrolled_window_set_policy(set_scroll, CAL_POLICY_NEVER, CAL_POLICY_AUTOMATIC);
    ctx->api.gtk_container_add(ctx->settings_window, set_scroll);

    void *set_page = ctx->api.gtk_box_new(CAL_ORIENT_VERTICAL, 10);
    ctx->api.gtk_container_set_border_width(set_page, 16);
    ctx->api.gtk_container_add(set_scroll, set_page);

    add_switch_row(ctx, set_page, "24-hour clock", 0, &ctx->sw_24h);
    add_switch_row(ctx, set_page, "Show seconds in popup", 1, &ctx->sw_sec_popup);
    add_switch_row(ctx, set_page, "Show seconds on panel", 2, &ctx->sw_sec_panel);
    add_switch_row(ctx, set_page, "Show bell icon in notification badge", 3, &ctx->sw_badge_icon);

    void *wk_row = ctx->api.gtk_box_new(CAL_ORIENT_HORIZONTAL, 8);
    void *wk_lbl = ctx->api.gtk_label_new("Week starts on");
    ctx->api.gtk_label_set_xalign(wk_lbl, 0.0f);
    ctx->wk_mon_btn = ctx->api.gtk_toggle_button_new_with_label("Monday");
    ctx->wk_sun_btn = ctx->api.gtk_toggle_button_new_with_label("Sunday");
    ctx->api.g_object_set_data(ctx->wk_mon_btn, "cal-ctx", ctx);
    ctx->api.g_object_set_data(ctx->wk_sun_btn, "cal-ctx", ctx);
    ctx->api.g_signal_connect_data(ctx->wk_mon_btn, "toggled", (GCallback)on_week_btn_toggled, (gpointer)0, NULL, 0);
    ctx->api.g_signal_connect_data(ctx->wk_sun_btn, "toggled", (GCallback)on_week_btn_toggled, (gpointer)1, NULL, 0);
    ctx->api.gtk_box_pack_start(wk_row, wk_lbl, 1, 1, 0);
    ctx->api.gtk_box_pack_end(wk_row, ctx->wk_sun_btn, 0, 0, 0);
    ctx->api.gtk_box_pack_end(wk_row, ctx->wk_mon_btn, 0, 0, 0);
    ctx->api.gtk_box_pack_start(set_page, wk_row, 0, 0, 0);

    void *p_lbl = ctx->api.gtk_label_new("Panel format:");
    ctx->api.gtk_label_set_xalign(p_lbl, 0.0f);
    ctx->api.gtk_box_pack_start(set_page, p_lbl, 0, 0, 0);

    void *p_grid = ctx->api.gtk_grid_new();
    ctx->api.gtk_grid_set_row_spacing(p_grid, 4);
    ctx->api.gtk_grid_set_column_spacing(p_grid, 6);
    for (int i = 0; i < 4; i++) {
        ctx->preset_btns[i] = ctx->api.gtk_toggle_button_new_with_label(PRESET_LABELS[i]);
        ctx->api.gtk_widget_set_hexpand(ctx->preset_btns[i], 1);
        ctx->api.g_object_set_data(ctx->preset_btns[i], "cal-ctx", ctx);
        ctx->api.g_signal_connect_data(ctx->preset_btns[i], "toggled", (GCallback)on_preset_toggled,
                                       (gpointer)(uintptr_t)i, NULL, 0);
        ctx->api.gtk_grid_attach(p_grid, ctx->preset_btns[i], i % 2, i / 2, 1, 1);
    }
    ctx->api.gtk_box_pack_start(set_page, p_grid, 0, 0, 0);

    static const char *layout_labels[3] = {"One line", "Time / Date", "Date / Time"};
    void *l_lbl = ctx->api.gtk_label_new("Panel layout:");
    ctx->api.gtk_label_set_xalign(l_lbl, 0.0f);
    ctx->api.gtk_box_pack_start(set_page, l_lbl, 0, 0, 0);

    void *l_row = ctx->api.gtk_box_new(CAL_ORIENT_HORIZONTAL, 6);
    for (int i = 0; i < 3; i++) {
        ctx->layout_btns[i] = ctx->api.gtk_toggle_button_new_with_label(layout_labels[i]);
        ctx->api.g_object_set_data(ctx->layout_btns[i], "cal-ctx", ctx);
        ctx->api.g_signal_connect_data(ctx->layout_btns[i], "toggled", (GCallback)on_layout_toggled,
                                       (gpointer)(uintptr_t)i, NULL, 0);
        ctx->api.gtk_box_pack_start(l_row, ctx->layout_btns[i], 1, 1, 0);
    }
    ctx->api.gtk_box_pack_start(set_page, l_row, 0, 0, 0);
}

/* ---------- Panel Button & Lifecycle Signals ---------- */

static void on_popup_hide(void *popup, gpointer data) {
    (void)popup;
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    ctx->in_toggle_sync = 1;
    if (ctx->api.gtk_toggle_button_get_active(ctx->panel_btn)) {
        ctx->api.gtk_toggle_button_set_active(ctx->panel_btn, 0);
    }
    ctx->api.gtk_stack_set_visible_child_name(ctx->stack, "calendar");
    ctx->in_toggle_sync = 0;
}

static void on_panel_btn_toggled(void *btn, gpointer data) {
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    set_panel_active(ctx, ctx->api.gtk_toggle_button_get_active(btn));
    if (ctx->in_toggle_sync) {
        return;
    }

    if (ctx->api.gtk_toggle_button_get_active(btn)) {
        if (!ctx->popup) {
            build_popup_window(ctx);
            ctx->api.g_signal_connect_data(ctx->popup, "hide", (GCallback)on_popup_hide, ctx, NULL, 0);
        }
        apply_theme_css(ctx);
        sync_dnd_button(ctx);
        store_load_notifications(&ctx->api, &ctx->notifications);
        if (ctx->notifications.unread_count > 0) {
            store_mark_all_notifications_read(&ctx->api);
            ctx->notifications.unread_count = 0;
        }
        refresh_calendar_grid(ctx);
        refresh_notification_pane(ctx);
        refresh_panel_and_clock(ctx);
        ctx->api.xfce_panel_plugin_popup_window(ctx->plugin, ctx->popup, ctx->panel_btn);
    } else if (ctx->popup && ctx->api.gtk_widget_get_visible(ctx->popup)) {
        ctx->api.gtk_widget_hide(ctx->popup);
    }
}

static void on_configure_plugin(void *plugin, gpointer data) {
    (void)plugin;
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    if (!ctx->settings_window) {
        build_settings_window(ctx);
    }
    sync_settings_widgets(ctx);
    ctx->api.gtk_widget_show_all(ctx->settings_window);
    ctx->api.gtk_window_present(ctx->settings_window);
}

static void on_about_plugin(void *plugin, gpointer data) {
    (void)plugin;
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    ctx->api.gtk_show_about_dialog(
        NULL,
        "program-name", "XFCE4 Calendar Applet",
        "version", "1.0.0",
        "comments", "Native GTK3 calendar, clock, and notification center for XFCE4 Panel.",
        "logo-icon-name", "x-office-calendar",
        NULL);
}

static gboolean on_size_changed(void *plugin, gint size, gpointer data) {
    (void)size;
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    gint icon_size = ctx->api.xfce_panel_plugin_get_icon_size(plugin);
    if (icon_size > 0) {
        ctx->api.gtk_image_set_pixel_size(ctx->panel_icon, icon_size);
        ctx->api.gtk_image_set_pixel_size(ctx->panel_badge_icon, icon_size);
    }
    apply_theme_css(ctx);
    return 1;
}

static void on_orientation_changed(void *plugin, int orientation, gpointer data) {
    (void)plugin;
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    ctx->api.gtk_orientable_set_orientation(ctx->panel_box, orientation);
}

static void on_free_data(void *plugin, gpointer data) {
    (void)plugin;
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    if (ctx->timer_id > 0) {
        ctx->api.g_source_remove(ctx->timer_id);
        ctx->timer_id = 0;
    }
    if (ctx->notification_fade_timer > 0) {
        ctx->api.g_source_remove(ctx->notification_fade_timer);
        ctx->notification_fade_timer = 0;
    }
    if (ctx->popup) {
        ctx->api.gtk_widget_destroy(ctx->popup);
        ctx->popup = NULL;
    }
    if (ctx->settings_window) {
        ctx->api.gtk_widget_destroy(ctx->settings_window);
        ctx->settings_window = NULL;
    }
    if (ctx->notifyd_channel) {
        ctx->api.g_object_unref(ctx->notifyd_channel);
        ctx->notifyd_channel = NULL;
    }
    free(ctx);
}

static void on_realize(void *plugin, gpointer data) {
    CalendarPlugin *ctx = (CalendarPlugin *)data;
    if (ctx->constructed) {
        return;
    }
    ctx->constructed = 1;

    apply_theme_css(ctx);

    int orientation = ctx->api.xfce_panel_plugin_get_orientation(plugin);
    ctx->panel_btn = ctx->api.xfce_panel_create_toggle_button();
    add_css_class(&ctx->api, ctx->panel_btn, "cal-panel-btn");
    ctx->panel_box = ctx->api.gtk_box_new(orientation, 0);
    ctx->panel_icon = ctx->api.gtk_image_new_from_icon_name("x-office-calendar-symbolic", 4);
    ctx->panel_label = ctx->api.gtk_label_new("");
    ctx->api.gtk_widget_set_margin_start(ctx->panel_box, 6);
    ctx->api.gtk_widget_set_margin_end(ctx->panel_box, 6);
    ctx->api.gtk_widget_set_margin_end(ctx->panel_icon, 2);
    ctx->panel_badge = ctx->api.gtk_box_new(CAL_ORIENT_HORIZONTAL, 3);
    ctx->panel_badge_icon = ctx->api.gtk_image_new_from_icon_name("notification-symbolic", 4);
    ctx->panel_badge_label = ctx->api.gtk_label_new("0");
    int badge_icon_size = ctx->api.xfce_panel_plugin_get_icon_size(plugin);
    if (badge_icon_size > 0) {
        ctx->api.gtk_image_set_pixel_size(ctx->panel_badge_icon, badge_icon_size);
    }
    /* an invisible "00" in the same grid cell reserves the real rendered width of two digits */
    void *badge_cell = ctx->api.gtk_grid_new();
    void *badge_sizer = ctx->api.gtk_label_new("");
    ctx->api.gtk_label_set_markup(badge_sizer, "<span font_features='tnum=1'>00</span>");
    ctx->api.gtk_widget_set_opacity(badge_sizer, 0.0);
    ctx->api.gtk_grid_attach(badge_cell, badge_sizer, 0, 0, 1, 1);
    ctx->api.gtk_grid_attach(badge_cell, ctx->panel_badge_label, 0, 0, 1, 1);
    ctx->api.gtk_box_pack_start(ctx->panel_badge, ctx->panel_badge_icon, 0, 0, 0);
    ctx->api.gtk_box_pack_start(ctx->panel_badge, badge_cell, 1, 0, 0);
    add_css_class(&ctx->api, ctx->panel_badge, "cal-panel-badge");
    ctx->panel_badge_count = -1;

    ctx->api.gtk_widget_set_halign(ctx->panel_icon, CAL_ALIGN_CENTER);
    ctx->api.gtk_widget_set_valign(ctx->panel_icon, CAL_ALIGN_CENTER);
    ctx->api.gtk_widget_set_halign(ctx->panel_label, CAL_ALIGN_CENTER);
    ctx->api.gtk_widget_set_valign(ctx->panel_label, CAL_ALIGN_CENTER);
    ctx->api.gtk_label_set_xalign(ctx->panel_label, 0.5f);
    ctx->api.gtk_label_set_justify(ctx->panel_label, 2); /* GTK_JUSTIFY_CENTER */
    ctx->api.gtk_widget_set_halign(ctx->panel_badge, CAL_ALIGN_CENTER);
    ctx->api.gtk_widget_set_valign(ctx->panel_badge, CAL_ALIGN_CENTER);
    ctx->api.gtk_widget_set_margin_end(ctx->panel_badge, 6);

    ctx->api.gtk_box_pack_start(ctx->panel_box, ctx->panel_badge, 0, 0, 0);
    ctx->api.gtk_box_pack_start(ctx->panel_box, ctx->panel_icon, 0, 0, 0);
    ctx->api.gtk_box_pack_start(ctx->panel_box, ctx->panel_label, 0, 0, 0);
    ctx->api.gtk_container_add(ctx->panel_btn, ctx->panel_box);
    ctx->api.gtk_container_add(plugin, ctx->panel_btn);
    ctx->api.xfce_panel_plugin_add_action_widget(plugin, ctx->panel_btn);

    ctx->api.xfce_panel_plugin_menu_show_configure(plugin);
    ctx->api.xfce_panel_plugin_menu_show_about(plugin);

    ctx->api.g_signal_connect_data(ctx->panel_btn, "toggled", (GCallback)on_panel_btn_toggled, ctx, NULL, 0);
    ctx->api.g_signal_connect_data(plugin, "size-changed", (GCallback)on_size_changed, ctx, NULL, 0);
    ctx->api.g_signal_connect_data(plugin, "orientation-changed", (GCallback)on_orientation_changed, ctx, NULL, 0);
    ctx->api.g_signal_connect_data(plugin, "configure-plugin", (GCallback)on_configure_plugin, ctx, NULL, 0);
    ctx->api.g_signal_connect_data(plugin, "about", (GCallback)on_about_plugin, ctx, NULL, 0);
    ctx->api.g_signal_connect_data(plugin, "free-data", (GCallback)on_free_data, ctx, NULL, 0);

    ctx->api.gtk_widget_show_all(ctx->panel_btn);
    refresh_panel_and_clock(ctx);
    ctx->timer_id = ctx->api.g_timeout_add_seconds(1, on_tick, ctx);
}

__attribute__((visibility("default")))
void *xfce_panel_module_construct(
    const gchar *name,
    gint unique_id,
    const gchar *display_name,
    const gchar *comment,
    gchar **arguments,
    void *screen) {
    if (!name || unique_id == -1 || !screen) {
        return NULL;
    }

    CalendarPlugin *ctx = calloc(1, sizeof(CalendarPlugin));
    if (!ctx) {
        return NULL;
    }
    if (!panel_api_init(&ctx->api)) {
        free(ctx);
        return NULL;
    }
    if (!ctx->api.xfconf_init(NULL)) {
        fprintf(stderr, "calendar-applet: failed to initialize xfconf\n");
        free(ctx);
        return NULL;
    }
    ctx->notifyd_channel = ctx->api.xfconf_channel_new("xfce4-notifyd");
    if (!ctx->notifyd_channel) {
        fprintf(stderr, "calendar-applet: failed to open xfce4-notifyd xfconf channel\n");
        free(ctx);
        return NULL;
    }
    ctx->api.g_signal_connect_data(
        ctx->notifyd_channel, "property-changed::/do-not-disturb",
        (GCallback)on_dnd_setting_changed, ctx, NULL, 0);
    g_get_data_fn = ctx->api.g_object_get_data;

    ctx->plugin = ctx->api.g_object_new(
        ctx->api.xfce_panel_plugin_get_type(),
        "name", name,
        "unique-id", unique_id,
        "display-name", display_name,
        "comment", comment,
        "arguments", arguments,
        "screen", screen,
        NULL);
    if (!ctx->plugin) {
        free(ctx);
        return NULL;
    }

    store_load_settings(&ctx->api, &ctx->settings);
    store_load_notifications(&ctx->api, &ctx->notifications);

    time_t now_ts = time(NULL);
    struct tm tm_now;
    localtime_r(&now_ts, &tm_now);
    ctx->view_year = tm_now.tm_year + 1900;
    ctx->view_month = tm_now.tm_mon + 1;
    ctx->sel_year = ctx->view_year;
    ctx->sel_month = ctx->view_month;
    ctx->sel_day = tm_now.tm_mday;
    ctx->last_today_y = ctx->sel_year;
    ctx->last_today_m = ctx->sel_month;
    ctx->last_today_d = ctx->sel_day;

    /* G_CONNECT_AFTER (1) matches XFCE_PANEL_PLUGIN_REGISTER */
    ctx->api.g_signal_connect_data(ctx->plugin, "realize", (GCallback)on_realize, ctx, NULL, 1);
    return ctx->plugin;
}
