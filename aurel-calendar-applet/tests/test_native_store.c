#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../plugin/panel_api.h"
#include "../plugin/store.h"

int main(void) {
    char tmp_dir[] = "/tmp/cal_c_test_XXXXXX";
    assert(mkdtemp(tmp_dir) != NULL);

    char cfg_env[256], data_env[256], cache_env[256];
    snprintf(cfg_env, sizeof(cfg_env), "%s/cfg", tmp_dir);
    snprintf(data_env, sizeof(data_env), "%s/data", tmp_dir);
    snprintf(cache_env, sizeof(cache_env), "%s/cache", tmp_dir);
    setenv("XDG_CONFIG_HOME", cfg_env, 1);
    setenv("XDG_DATA_HOME", data_env, 1);
    setenv("XDG_CACHE_HOME", cache_env, 1);

    PanelApi api;
    assert(panel_api_init(&api) == 1);

    /* Calendar math */
    assert(cal_days_in_month(2024, 2) == 29);
    assert(cal_days_in_month(2026, 2) == 28);
    assert(cal_weekday_mon0(2026, 12, 11) == 4); /* Friday */
    assert(cal_iso_week(2026, 12, 11) == 50);

    int lunar_year, lunar_month, lunar_day, is_leap_month;
    assert(cal_solar_to_lunar(2024, 2, 10, &lunar_year, &lunar_month, &lunar_day, &is_leap_month));
    assert(lunar_year == 2024 && lunar_month == 1 && lunar_day == 1 && !is_leap_month);
    assert(cal_solar_to_lunar(2023, 3, 22, &lunar_year, &lunar_month, &lunar_day, &is_leap_month));
    assert(lunar_year == 2023 && lunar_month == 2 && lunar_day == 1 && is_leap_month);
    assert(!cal_solar_to_lunar(2023, 2, 29, &lunar_year, &lunar_month, &lunar_day, &is_leap_month));

    int y = 2026, m = 12, d = 31;
    cal_add_days(&y, &m, &d, 1);
    assert(y == 2027 && m == 1 && d == 1);

    /* Settings roundtrip */
    AppletSettings s;
    store_load_settings(&api, &s);
    assert(s.use_24h == 1 && s.week_starts_sunday == 0);
    s.use_24h = 0;
    s.week_starts_sunday = 1;
    s.panel_preset = 2;
    store_save_settings(&api, &s);

    AppletSettings s2;
    store_load_settings(&api, &s2);
    assert(s2.use_24h == 0 && s2.week_starts_sunday == 1 && s2.panel_preset == 2);

    /* Create mock xfce4-notifyd log.sqlite and test notification store */
    char notify_dir[320], db_path[360];
    snprintf(notify_dir, sizeof(notify_dir), "%s/xfce4/notifyd", cache_env);
    api.g_mkdir_with_parents(notify_dir, 0755);
    snprintf(db_path, sizeof(db_path), "%s/log.sqlite", notify_dir);

    void *db = NULL;
    assert(api.sqlite3_open_v2(db_path, &db, 0x00000002 | 0x00000004, NULL) == 0);
    assert(api.sqlite3_exec(
        db,
        "CREATE TABLE notifications ("
        "id TEXT PRIMARY KEY NOT NULL, timestamp INTEGER NOT NULL, tz_identifier TEXT NOT NULL,"
        "app_id TEXT, app_name TEXT, icon_id TEXT, summary TEXT, body TEXT,"
        "actions BLOB, expire_timeout INTEGER, is_read INTEGER NOT NULL DEFAULT FALSE);",
        NULL, NULL, NULL) == 0);
    assert(api.sqlite3_exec(
        db,
        "INSERT INTO notifications (id, timestamp, tz_identifier, app_name, icon_id, summary, body, is_read) VALUES "
        "('n1', 1797001000000000, 'Asia/Ho_Chi_Minh', 'Firefox', 'firefox', 'Download complete', 'file.tar.gz', 0),"
        "('n2', 1797002000000000, 'Asia/Ho_Chi_Minh', 'Terminal', 'utilities-terminal', 'Build finished', '0 errors', 1);",
        NULL, NULL, NULL) == 0);
    api.sqlite3_close(db);

    NotifyList nl;
    store_load_notifications(&api, &nl);
    assert(nl.count == 2);
    assert(nl.unread_count == 1);
    assert(strcmp(nl.items[0].id, "n2") == 0);
    assert(strcmp(nl.items[1].id, "n1") == 0);

    store_mark_all_notifications_read(&api);
    store_load_notifications(&api, &nl);
    assert(nl.unread_count == 0);

    store_delete_notification(&api, "n2");
    store_load_notifications(&api, &nl);
    assert(nl.count == 1 && strcmp(nl.items[0].id, "n1") == 0);

    store_clear_notifications(&api);
    store_load_notifications(&api, &nl);
    assert(nl.count == 0);

    printf("All native C notification store & calendar tests passed!\n");
    return 0;
}
