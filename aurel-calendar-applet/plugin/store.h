#ifndef CALENDAR_STORE_H
#define CALENDAR_STORE_H

#include <time.h>

#include "panel_api.h"

#define MAX_NOTIFICATIONS 50

typedef struct {
    int use_24h;
    int show_seconds_popup;
    int show_seconds_panel;
    int week_starts_sunday;
    int show_week_numbers;
    int show_panel_icon;
    int show_badge_icon;
    int panel_preset; /* 0..3 */
    int panel_layout; /* 0 one line, 1 time over date, 2 date over time */
} AppletSettings;

typedef struct {
    char id[128];
    time_t timestamp;
    char app_name[96];
    char icon_id[192];
    char summary[256];
    char body[512];
    int is_read;
} NotifyItem;

typedef struct {
    NotifyItem items[MAX_NOTIFICATIONS];
    int count;
    int unread_count;
} NotifyList;

void store_default_settings(AppletSettings *s);
void store_load_settings(const PanelApi *api, AppletSettings *s);
void store_save_settings(const PanelApi *api, const AppletSettings *s);

void store_load_notifications(const PanelApi *api, NotifyList *list);
void store_delete_notification(const PanelApi *api, const char *id);
void store_clear_notifications(const PanelApi *api);
void store_mark_all_notifications_read(const PanelApi *api);

void cal_resolve_panel_strftime(const AppletSettings *s, char *out, size_t out_sz);
int cal_days_in_month(int year, int month);
int cal_weekday_mon0(int year, int month, int day); /* 0=Mon..6=Sun */
int cal_iso_week(int year, int month, int day);
void cal_add_days(int *year, int *month, int *day, int delta);
int cal_solar_to_lunar(int year, int month, int day, int *lunar_year,
                       int *lunar_month, int *lunar_day, int *is_leap_month);
void cal_format_notify_time(time_t ts, int use_24h, char *out, size_t out_sz);

#endif
