#include "store.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846
#define LUNAR_TIMEZONE 7.0

#define SQLITE_OK 0
#define SQLITE_ROW 100
#define SQLITE_OPEN_READONLY 0x00000001
#define SQLITE_OPEN_READWRITE 0x00000002

void store_default_settings(AppletSettings *s) {
    s->use_24h = 1;
    s->show_seconds_popup = 1;
    s->show_seconds_panel = 0;
    s->week_starts_sunday = 0;
    s->show_week_numbers = 1;
    s->show_panel_icon = 1;
    s->show_badge_icon = 1;
    s->panel_preset = 0;
    s->panel_layout = 0;
}

static void build_settings_path(const PanelApi *api, char *out, size_t out_sz, int create_dir) {
    const char *cfg = api->g_get_user_config_dir();
    char dir[480];
    snprintf(dir, sizeof(dir), "%s/xfce4-calendar-applet", cfg);
    if (create_dir) {
        api->g_mkdir_with_parents(dir, 0755);
    }
    snprintf(out, out_sz, "%s/settings.ini", dir);
}

static void build_notify_db_path(const PanelApi *api, char *out, size_t out_sz) {
    const char *cache = api->g_get_user_cache_dir();
    snprintf(out, out_sz, "%s/xfce4/notifyd/log.sqlite", cache);
}

static int read_bool_or_default(const PanelApi *api, void *kf, const char *key, int def_val) {
    if (!api->g_key_file_has_key(kf, "calendar", key, NULL)) {
        return def_val;
    }
    void *err = NULL;
    gboolean val = api->g_key_file_get_boolean(kf, "calendar", key, &err);
    if (err) {
        api->g_error_free(err);
        return def_val;
    }
    return val ? 1 : 0;
}

void store_load_settings(const PanelApi *api, AppletSettings *s) {
    store_default_settings(s);
    char path[512];
    build_settings_path(api, path, sizeof(path), 0);

    void *kf = api->g_key_file_new();
    if (!kf) {
        return;
    }
    if (api->g_key_file_load_from_file(kf, path, 0, NULL)) {
        s->use_24h = read_bool_or_default(api, kf, "use_24h", 1);
        s->show_seconds_popup = read_bool_or_default(api, kf, "show_seconds_popup", 1);
        s->show_seconds_panel = read_bool_or_default(api, kf, "show_seconds_panel", 0);
        s->week_starts_sunday = read_bool_or_default(api, kf, "week_starts_sunday", 0);
        s->show_week_numbers = read_bool_or_default(api, kf, "show_week_numbers", 1);
        s->show_panel_icon = read_bool_or_default(api, kf, "show_panel_icon", 1);
        s->show_badge_icon = read_bool_or_default(api, kf, "show_badge_icon", 1);

        char *preset = api->g_key_file_get_string(kf, "calendar", "panel_preset", NULL);
        if (preset) {
            int p = atoi(preset);
            if (p >= 0 && p <= 3) {
                s->panel_preset = p;
            }
            api->g_free(preset);
        }

        char *layout = api->g_key_file_get_string(kf, "calendar", "panel_layout", NULL);
        if (layout) {
            int l = atoi(layout);
            if (l >= 0 && l <= 2) {
                s->panel_layout = l;
            }
            api->g_free(layout);
        }
    }
    api->g_key_file_free(kf);
}

void store_save_settings(const PanelApi *api, const AppletSettings *s) {
    char path[512];
    build_settings_path(api, path, sizeof(path), 1);

    void *kf = api->g_key_file_new();
    if (!kf) {
        return;
    }
    api->g_key_file_set_boolean(kf, "calendar", "use_24h", s->use_24h);
    api->g_key_file_set_boolean(kf, "calendar", "show_seconds_popup", s->show_seconds_popup);
    api->g_key_file_set_boolean(kf, "calendar", "show_seconds_panel", s->show_seconds_panel);
    api->g_key_file_set_boolean(kf, "calendar", "week_starts_sunday", s->week_starts_sunday);
    api->g_key_file_set_boolean(kf, "calendar", "show_week_numbers", s->show_week_numbers);
    api->g_key_file_set_boolean(kf, "calendar", "show_panel_icon", s->show_panel_icon);
    api->g_key_file_set_boolean(kf, "calendar", "show_badge_icon", s->show_badge_icon);

    char preset_str[8];
    snprintf(preset_str, sizeof(preset_str), "%d", s->panel_preset);
    api->g_key_file_set_string(kf, "calendar", "panel_preset", preset_str);

    char layout_str[8];
    snprintf(layout_str, sizeof(layout_str), "%d", s->panel_layout);
    api->g_key_file_set_string(kf, "calendar", "panel_layout", layout_str);

    api->g_key_file_save_to_file(kf, path, NULL);
    api->g_key_file_free(kf);
}

static int sqlite_ready(const PanelApi *api) {
    return api->sqlite3_open_v2 && api->sqlite3_close && api->sqlite3_prepare_v2 &&
           api->sqlite3_step && api->sqlite3_finalize && api->sqlite3_column_text &&
           api->sqlite3_column_int64 && api->sqlite3_column_int;
}

static void copy_col_text(const PanelApi *api, void *stmt, int col, char *dst, size_t dst_sz) {
    const unsigned char *txt = api->sqlite3_column_text(stmt, col);
    if (txt) {
        snprintf(dst, dst_sz, "%s", (const char *)txt);
    } else {
        dst[0] = '\0';
    }
}

void store_load_notifications(const PanelApi *api, NotifyList *list) {
    list->count = 0;
    list->unread_count = 0;
    if (!sqlite_ready(api)) {
        return;
    }

    char db_path[512];
    build_notify_db_path(api, db_path, sizeof(db_path));

    void *db = NULL;
    if (api->sqlite3_open_v2(db_path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db) api->sqlite3_close(db);
        return;
    }
    if (api->sqlite3_busy_timeout) {
        api->sqlite3_busy_timeout(db, 200);
    }

    const char *sql =
        "SELECT id, timestamp, COALESCE(NULLIF(app_name, ''), NULLIF(app_id, ''), ''), "
        "COALESCE(icon_id, ''), COALESCE(summary, ''), COALESCE(body, ''), COALESCE(is_read, 0) "
        "FROM notifications ORDER BY timestamp DESC LIMIT 50";
    void *stmt = NULL;
    if (api->sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        while (list->count < MAX_NOTIFICATIONS && api->sqlite3_step(stmt) == SQLITE_ROW) {
            NotifyItem *it = &list->items[list->count++];
            memset(it, 0, sizeof(*it));
            copy_col_text(api, stmt, 0, it->id, sizeof(it->id));

            int64_t raw_ts = api->sqlite3_column_int64(stmt, 1);
            it->timestamp = (raw_ts > 100000000000LL) ? (time_t)(raw_ts / 1000000LL) : (time_t)raw_ts;

            copy_col_text(api, stmt, 2, it->app_name, sizeof(it->app_name));
            copy_col_text(api, stmt, 3, it->icon_id, sizeof(it->icon_id));
            copy_col_text(api, stmt, 4, it->summary, sizeof(it->summary));
            copy_col_text(api, stmt, 5, it->body, sizeof(it->body));
            it->is_read = api->sqlite3_column_int(stmt, 6) ? 1 : 0;
            if (!it->is_read) {
                list->unread_count++;
            }
        }
        api->sqlite3_finalize(stmt);
    }
    api->sqlite3_close(db);
}

void store_delete_notification(const PanelApi *api, const char *id) {
    if (!sqlite_ready(api) || !api->sqlite3_bind_text || !id || !id[0]) {
        return;
    }

    char db_path[512];
    build_notify_db_path(api, db_path, sizeof(db_path));

    void *db = NULL;
    if (api->sqlite3_open_v2(db_path, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
        if (db) api->sqlite3_close(db);
        return;
    }
    if (api->sqlite3_busy_timeout) {
        api->sqlite3_busy_timeout(db, 200);
    }

    void *stmt = NULL;
    if (api->sqlite3_prepare_v2(db, "DELETE FROM notifications WHERE id = ?", -1, &stmt, NULL) == SQLITE_OK) {
        api->sqlite3_bind_text(stmt, 1, id, -1, (void (*)(void *))(intptr_t)-1);
        api->sqlite3_step(stmt);
        api->sqlite3_finalize(stmt);
    }
    api->sqlite3_close(db);
}

void store_clear_notifications(const PanelApi *api) {
    if (!sqlite_ready(api) || !api->sqlite3_exec) {
        return;
    }

    char db_path[512];
    build_notify_db_path(api, db_path, sizeof(db_path));

    void *db = NULL;
    if (api->sqlite3_open_v2(db_path, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
        if (db) api->sqlite3_close(db);
        return;
    }
    if (api->sqlite3_busy_timeout) {
        api->sqlite3_busy_timeout(db, 200);
    }
    api->sqlite3_exec(db, "DELETE FROM notifications", NULL, NULL, NULL);
    api->sqlite3_close(db);
}

void store_mark_all_notifications_read(const PanelApi *api) {
    if (!sqlite_ready(api) || !api->sqlite3_exec) {
        return;
    }

    char db_path[512];
    build_notify_db_path(api, db_path, sizeof(db_path));

    void *db = NULL;
    if (api->sqlite3_open_v2(db_path, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
        if (db) api->sqlite3_close(db);
        return;
    }
    if (api->sqlite3_busy_timeout) {
        api->sqlite3_busy_timeout(db, 200);
    }
    api->sqlite3_exec(db, "UPDATE notifications SET is_read = 1 WHERE is_read = 0", NULL, NULL, NULL);
    api->sqlite3_close(db);
}

void cal_resolve_panel_strftime(const AppletSettings *s, char *out, size_t out_sz) {
    const char *time_tok = s->use_24h
        ? (s->show_seconds_panel ? "%H:%M:%S" : "%H:%M")
        : (s->show_seconds_panel ? "%-I:%M:%S %p" : "%-I:%M %p");

    /* Two-line layouts; the "time only" preset has no date, so it stays on one line. */
    if (s->panel_layout != 0 && s->panel_preset != 3) {
        const char *date_tok = s->panel_preset == 1 ? "%b %d"
                             : s->panel_preset == 2 ? "%Y-%m-%d"
                             : "%a, %b %d";
        snprintf(out, out_sz, "%s\n%s",
                 s->panel_layout == 1 ? time_tok : date_tok,
                 s->panel_layout == 1 ? date_tok : time_tok);
        return;
    }

    switch (s->panel_preset) {
    case 1:
        snprintf(out, out_sz, "%s • %%b %%d", time_tok);
        break;
    case 2:
        snprintf(out, out_sz, "%%Y-%%m-%%d %s", time_tok);
        break;
    case 3:
        snprintf(out, out_sz, "%s", time_tok);
        break;
    default:
        snprintf(out, out_sz, "%%a, %%b %%d  %s", time_tok);
        break;
    }
}

int cal_days_in_month(int year, int month) {
    static const int mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 2) {
        int leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
        return leap ? 29 : 28;
    }
    return mdays[(month - 1) % 12];
}

int cal_weekday_mon0(int year, int month, int day) {
    struct tm t = {0};
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = day;
    t.tm_hour = 12;
    mktime(&t);
    return (t.tm_wday + 6) % 7; /* 0=Mon .. 6=Sun */
}

int cal_iso_week(int year, int month, int day) {
    struct tm t = {0};
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = day;
    t.tm_hour = 12;
    mktime(&t);
    char buf[8];
    strftime(buf, sizeof(buf), "%V", &t);
    return atoi(buf);
}

void cal_add_days(int *year, int *month, int *day, int delta) {
    struct tm t = {0};
    t.tm_year = *year - 1900;
    t.tm_mon = *month - 1;
    t.tm_mday = *day + delta;
    t.tm_hour = 12;
    mktime(&t);
    *year = t.tm_year + 1900;
    *month = t.tm_mon + 1;
    *day = t.tm_mday;
}

static int julian_day_from_date(int day, int month, int year) {
    int a = (14 - month) / 12;
    int y = year + 4800 - a;
    int m = month + 12 * a - 3;
    int jd = day + (153 * m + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045;
    if (jd < 2299161) {
        jd = day + (153 * m + 2) / 5 + 365 * y + y / 4 - 32083;
    }
    return jd;
}

static double new_moon(int k) {
    double t = k / 1236.85;
    double t2 = t * t;
    double t3 = t2 * t;
    double dr = PI / 180.0;
    double jd = 2415020.75933 + 29.53058868 * k + 0.0001178 * t2 - 0.000000155 * t3;
    jd += 0.00033 * sin((166.56 + 132.87 * t - 0.009173 * t2) * dr);

    double m = 359.2242 + 29.10535608 * k - 0.0000333 * t2 - 0.00000347 * t3;
    double m_pr = 306.0253 + 385.81691806 * k + 0.0107306 * t2 + 0.00001236 * t3;
    double f = 21.2964 + 390.67050646 * k - 0.0016528 * t2 - 0.00000239 * t3;
    double c = (0.1734 - 0.000393 * t) * sin(m * dr) + 0.0021 * sin(2 * m * dr);
    c += -0.4068 * sin(m_pr * dr) + 0.0161 * sin(2 * m_pr * dr);
    c += -0.0004 * sin(3 * m_pr * dr) + 0.0104 * sin(2 * f * dr);
    c += -0.0051 * sin((m + m_pr) * dr) - 0.0074 * sin((m - m_pr) * dr);
    c += 0.0004 * sin((2 * f + m) * dr) - 0.0004 * sin((2 * f - m) * dr);
    c += -0.0006 * sin((2 * f + m_pr) * dr) + 0.0010 * sin((2 * f - m_pr) * dr);
    c += 0.0005 * sin((2 * m_pr + m) * dr);

    double delta_t;
    if (t < -11) {
        delta_t = 0.001 + 0.000839 * t + 0.0002261 * t2 - 0.00000845 * t3 - 0.000000081 * t2 * t2;
    } else {
        delta_t = -0.000278 + 0.000265 * t + 0.000262 * t2;
    }
    return jd + c - delta_t;
}

static int new_moon_day(int k) {
    return (int)floor(new_moon(k) + 0.5 + LUNAR_TIMEZONE / 24.0);
}

static int sun_longitude_sector(int day_number) {
    double t = (day_number - 2451545.5 - LUNAR_TIMEZONE / 24.0) / 36525.0;
    double t2 = t * t;
    double m = 357.52910 + 35999.05030 * t - 0.0001559 * t2 - 0.00000048 * t2 * t;
    double l0 = 280.46645 + 36000.76983 * t + 0.0003032 * t2;
    double dl = (1.914600 - 0.004817 * t - 0.000014 * t2) * sin((PI / 180.0) * m);
    dl += (0.019993 - 0.000101 * t) * sin((PI / 90.0) * m);
    dl += 0.000290 * sin((PI / 60.0) * m);
    double longitude = (l0 + dl) * PI / 180.0;
    longitude -= 2 * PI * floor(longitude / (2 * PI));
    return (int)floor(longitude / (PI / 6.0));
}

static int lunar_month_11(int year) {
    int off = julian_day_from_date(31, 12, year) - 2415021;
    int k = (int)floor(off / 29.530588853);
    int nm = new_moon_day(k);
    if (sun_longitude_sector(nm) >= 9) {
        nm = new_moon_day(k - 1);
    }
    return nm;
}

static int leap_month_offset(int month_11) {
    int k = (int)floor(0.5 + (month_11 - 2415021.076998695) / 29.530588853);
    int last = 0;
    int i = 1;
    int arc = sun_longitude_sector(new_moon_day(k + i));
    do {
        last = arc;
        i++;
        arc = sun_longitude_sector(new_moon_day(k + i));
    } while (arc != last && i < 14);
    return i - 1;
}

int cal_solar_to_lunar(int year, int month, int day, int *lunar_year,
                       int *lunar_month, int *lunar_day, int *is_leap_month) {
    if (month < 1 || month > 12 || day < 1 || day > cal_days_in_month(year, month) ||
        !lunar_year || !lunar_month || !lunar_day || !is_leap_month) {
        return 0;
    }

    int day_number = julian_day_from_date(day, month, year);
    int k = (int)floor((day_number - 2415021.0) / 29.530588853);
    int month_start = new_moon_day(k + 1);
    int month_k = k + 1;
    if (month_start > day_number) {
        month_start = new_moon_day(k);
        month_k = k;
    }

    int a11 = lunar_month_11(year);
    int b11 = a11;
    int lunar_year_value;
    if (a11 >= month_start) {
        lunar_year_value = year;
        a11 = lunar_month_11(year - 1);
    } else {
        lunar_year_value = year + 1;
        b11 = lunar_month_11(year + 1);
    }

    int lunar_day_value = day_number - month_start + 1;
    int a11_k = (int)floor(0.5 + (a11 - 2415021.076998695) / 29.530588853);
    int diff = month_k - a11_k;
    int lunar_month_value = diff + 11;
    int leap = 0;
    if (b11 - a11 > 365) {
        int leap_diff = leap_month_offset(a11);
        if (diff >= leap_diff) {
            lunar_month_value = diff + 10;
            leap = diff == leap_diff;
        }
    }
    if (lunar_month_value > 12) {
        lunar_month_value -= 12;
    }
    if (lunar_month_value >= 11 && diff < 4) {
        lunar_year_value--;
    }

    *lunar_year = lunar_year_value;
    *lunar_month = lunar_month_value;
    *lunar_day = lunar_day_value;
    *is_leap_month = leap;
    return 1;
}

void cal_format_notify_time(time_t ts, int use_24h, char *out, size_t out_sz) {
    time_t now = time(NULL);
    long diff = (long)(now - ts);
    if (diff >= 0 && diff < 60) {
        snprintf(out, out_sz, "Just now");
        return;
    }
    if (diff >= 60 && diff < 3600) {
        snprintf(out, out_sz, "%ldm ago", diff / 60);
        return;
    }

    struct tm tm_ts, tm_now;
    localtime_r(&ts, &tm_ts);
    localtime_r(&now, &tm_now);
    if (tm_ts.tm_year == tm_now.tm_year && tm_ts.tm_yday == tm_now.tm_yday) {
        strftime(out, out_sz, use_24h ? "%H:%M" : "%-I:%M %p", &tm_ts);
    } else {
        strftime(out, out_sz, use_24h ? "%b %-d, %H:%M" : "%b %-d, %-I:%M %p", &tm_ts);
    }
}
