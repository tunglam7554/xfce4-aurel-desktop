use crate::pages::language_config;
use gtk::gio;
use gtk::glib;
use gtk::prelude::ToVariant;
use std::path::PathBuf;
use std::process::Command;

const TIMEDATE_DEST: &str = "org.freedesktop.timedate1";
const TIMEDATE_PATH: &str = "/org/freedesktop/timedate1";
const TIMEDATE_IFACE: &str = "org.freedesktop.timedate1";
const DBUS_PROPS_IFACE: &str = "org.freedesktop.DBus.Properties";

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ClockFormat {
    Hour24,
    Hour12,
}

impl ClockFormat {
    /// The effective format: the user's override, else the region's default.
    pub fn load() -> Self {
        Prefs::load().clock.unwrap_or_else(|| locale_clock(&current_region()))
    }

    /// Saves an explicit override, keeping the other preferences.
    pub fn save(self) -> Result<(), String> {
        Prefs { clock: Some(self), ..Prefs::load() }.save()
    }

    pub fn format_time(self, dt: &glib::DateTime) -> String {
        let pattern = match self {
            Self::Hour24 => "%H:%M:%S",
            Self::Hour12 => "%I:%M:%S %p",
        };
        dt.format(pattern)
            .map(|s| s.to_string())
            .unwrap_or_default()
    }

    pub fn format_date(self, dt: &glib::DateTime) -> String {
        dt.format("%A, %e %B %Y")
            .map(|s| s.to_string())
            .unwrap_or_default()
    }
}

/// Days are numbered from Sunday = 0.
pub const SUNDAY: u8 = 0;
pub const MONDAY: u8 = 1;
pub const SATURDAY: u8 = 6;

/// Aurel Settings' own preferences; `None` follows the region.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Prefs {
    pub clock: Option<ClockFormat>,
    pub first_day: Option<u8>,
}

impl Prefs {
    pub fn load() -> Self {
        config_path()
            .and_then(|path| std::fs::read_to_string(path).ok())
            .map(|content| Self::parse(&content))
            .unwrap_or_default()
    }

    fn parse(content: &str) -> Self {
        let mut prefs = Self::default();
        for line in content.lines() {
            match line.trim().split_once('=') {
                Some(("clock_format", "12h")) => prefs.clock = Some(ClockFormat::Hour12),
                Some(("clock_format", "24h")) => prefs.clock = Some(ClockFormat::Hour24),
                Some(("first_weekday", "sunday")) => prefs.first_day = Some(SUNDAY),
                Some(("first_weekday", "monday")) => prefs.first_day = Some(MONDAY),
                Some(("first_weekday", "saturday")) => prefs.first_day = Some(SATURDAY),
                _ => {}
            }
        }
        prefs
    }

    fn serialize(self) -> String {
        let clock = match self.clock {
            Some(ClockFormat::Hour12) => "12h",
            Some(ClockFormat::Hour24) => "24h",
            None => "auto",
        };
        let day = match self.first_day {
            Some(SUNDAY) => "sunday",
            Some(MONDAY) => "monday",
            Some(SATURDAY) => "saturday",
            _ => "auto",
        };
        format!("clock_format={clock}\nfirst_weekday={day}\n")
    }

    pub fn save(self) -> Result<(), String> {
        let path = config_path().ok_or_else(|| "Could not locate config directory.".to_string())?;
        if let Some(parent) = path.parent() {
            std::fs::create_dir_all(parent)
                .map_err(|err| format!("Failed to create config directory: {err}"))?;
        }
        std::fs::write(&path, self.serialize())
            .map_err(|err| format!("Failed to save date and time preferences: {err}"))
    }
}

fn current_region() -> String {
    language_config::normalize(&language_config::current_region())
}

fn locale_data(locale: &str, keys: &[&str]) -> String {
    Command::new("locale")
        .arg("-k")
        .args(keys)
        .env("LC_ALL", locale)
        .output()
        .map(|out| String::from_utf8_lossy(&out.stdout).into_owned())
        .unwrap_or_default()
}

/// Whether the locale's own time format uses a 12-hour clock.
pub fn locale_clock(locale: &str) -> ClockFormat {
    let format = locale_data(locale, &["t_fmt"]);
    if ["%r", "%I", "%l", "%OI"].iter().any(|code| format.contains(code)) {
        ClockFormat::Hour12
    } else {
        ClockFormat::Hour24
    }
}

/// glibc counts `first_weekday` from the date in `week-1stday`.
fn parse_first_day(data: &str) -> u8 {
    let value = |key: &str| data.lines().find_map(|l| l.strip_prefix(key));
    let origin = if value("week-1stday=") == Some("19971201") { MONDAY } else { SUNDAY };
    let first: u8 = value("first_weekday=").and_then(|v| v.parse().ok()).unwrap_or(1);
    (origin + first.clamp(1, 7) - 1) % 7
}

pub fn locale_first_day(locale: &str) -> u8 {
    parse_first_day(&locale_data(locale, &["first_weekday", "week-1stday"]))
}

/// The effective first day of the week.
pub fn first_day() -> u8 {
    Prefs::load().first_day.unwrap_or_else(|| locale_first_day(&current_region()))
}

fn config_path() -> Option<PathBuf> {
    let base = std::env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".config")))?;
    Some(base.join("aurel-settings").join("datetime.conf"))
}

#[derive(Clone, Debug)]
pub struct DateTimeStatus {
    pub timezone: String,
    pub can_ntp: bool,
    pub ntp_enabled: bool,
    pub ntp_synchronized: bool,
    pub timedated_available: bool,
    pub auto_timezone_supported: bool,
    pub error: Option<String>,
}

impl Default for DateTimeStatus {
    fn default() -> Self {
        Self {
            timezone: fallback_timezone().unwrap_or_else(|| "UTC".to_string()),
            can_ntp: false,
            ntp_enabled: false,
            ntp_synchronized: false,
            timedated_available: false,
            auto_timezone_supported: false,
            error: None,
        }
    }
}

#[derive(Clone, Debug)]
pub struct TimeZoneEntry {
    pub id: String,
    pub region: String,
    pub city: String,
    pub offset_label: String,
}

impl TimeZoneEntry {
    pub fn display_name(&self) -> String {
        if self.region.is_empty() {
            self.city.clone()
        } else {
            format!("{} ({})", self.city, self.region)
        }
    }
}

/// Reads the current system date/time status from `systemd-timedated` D-Bus,
/// falling back to `timedatectl` and `/etc/localtime` if unavailable.
pub fn status() -> DateTimeStatus {
    if let Ok(conn) = gio::bus_get_sync(gio::BusType::System, gio::Cancellable::NONE) {
        if let Some(tz) = dbus_get_string(&conn, "Timezone") {
            let can_ntp = dbus_get_bool(&conn, "CanNTP").unwrap_or(false);
            let ntp_enabled = dbus_get_bool(&conn, "NTP").unwrap_or(false);
            let ntp_synchronized = dbus_get_bool(&conn, "NTPSynchronized").unwrap_or(false);
            let auto_tz = dbus_service_exists(&conn, "org.freedesktop.GeoClue2");
            return DateTimeStatus {
                timezone: tz,
                can_ntp,
                ntp_enabled,
                ntp_synchronized,
                timedated_available: true,
                auto_timezone_supported: auto_tz,
                error: None,
            };
        }
    }

    // Fallback: timedatectl show
    if let Ok(output) = Command::new("timedatectl")
        .args([
            "show",
            "-p",
            "Timezone",
            "-p",
            "CanNTP",
            "-p",
            "NTP",
            "-p",
            "NTPSynchronized",
        ])
        .output()
    {
        if output.status.success() {
            let text = String::from_utf8_lossy(&output.stdout);
            let mut st = DateTimeStatus {
                timedated_available: true,
                ..Default::default()
            };
            for line in text.lines() {
                if let Some((k, v)) = line.split_once('=') {
                    match k.trim() {
                        "Timezone" if !v.trim().is_empty() => st.timezone = v.trim().to_string(),
                        "CanNTP" => st.can_ntp = v.trim() == "yes",
                        "NTP" => st.ntp_enabled = v.trim() == "yes",
                        "NTPSynchronized" => st.ntp_synchronized = v.trim() == "yes",
                        _ => {}
                    }
                }
            }
            return st;
        }
    }

    DateTimeStatus {
        error: Some("systemd-timedated is not available in this session.".to_string()),
        ..Default::default()
    }
}

/// Enables or disables automatic NTP synchronization.
pub fn set_ntp(enabled: bool) -> Result<(), String> {
    if let Ok(conn) = gio::bus_get_sync(gio::BusType::System, gio::Cancellable::NONE) {
        let args = glib::Variant::tuple_from_iter([enabled.to_variant(), true.to_variant()]);
        match conn.call_sync(
            Some(TIMEDATE_DEST),
            TIMEDATE_PATH,
            TIMEDATE_IFACE,
            "SetNTP",
            Some(&args),
            None,
            gio::DBusCallFlags::ALLOW_INTERACTIVE_AUTHORIZATION,
            60_000,
            gio::Cancellable::NONE,
        ) {
            Ok(_) => return Ok(()),
            Err(err) => {
                let msg = err.to_string();
                if is_cancelled_error(&msg) {
                    return Err("Authorization was cancelled.".to_string());
                }
                return Err(format!("Failed to update automatic time synchronization: {msg}"));
            }
        }
    }

    let flag = if enabled { "true" } else { "false" };
    run_timedatectl(&["set-ntp", flag])
}

/// Sets the system date and time manually (local time components).
pub fn set_time_manual(
    year: i32,
    month: i32,
    day: i32,
    hour: i32,
    minute: i32,
    second: i32,
) -> Result<(), String> {
    let local_dt = glib::DateTime::from_local(year, month, day, hour, minute, second as f64)
        .map_err(|_| "The selected date or time is invalid.".to_string())?;
    let usec = local_dt
        .to_unix()
        .checked_mul(1_000_000)
        .ok_or_else(|| "Selected date/time is out of supported range.".to_string())?;

    if let Ok(conn) = gio::bus_get_sync(gio::BusType::System, gio::Cancellable::NONE) {
        let args = glib::Variant::tuple_from_iter([
            usec.to_variant(),
            false.to_variant(),
            true.to_variant(),
        ]);
        match conn.call_sync(
            Some(TIMEDATE_DEST),
            TIMEDATE_PATH,
            TIMEDATE_IFACE,
            "SetTime",
            Some(&args),
            None,
            gio::DBusCallFlags::ALLOW_INTERACTIVE_AUTHORIZATION,
            60_000,
            gio::Cancellable::NONE,
        ) {
            Ok(_) => return Ok(()),
            Err(err) => {
                let msg = err.to_string();
                if is_cancelled_error(&msg) {
                    return Err("Authorization was cancelled.".to_string());
                }
                return Err(format!("Failed to set system date and time: {msg}"));
            }
        }
    }

    let formatted = format!("{year:04}-{month:02}-{day:02} {hour:02}:{minute:02}:{second:02}");
    run_timedatectl(&["set-time", &formatted])
}

/// Sets the system IANA time zone.
pub fn set_timezone(tz_id: &str) -> Result<(), String> {
    let tz_id = tz_id.trim();
    if tz_id.is_empty() || tz_id.contains("..") {
        return Err("Invalid time zone identifier.".to_string());
    }
    let zone_file = PathBuf::from("/usr/share/zoneinfo").join(tz_id);
    if !zone_file.is_file() {
        return Err(format!("Time zone “{tz_id}” was not found on this system."));
    }

    if let Ok(conn) = gio::bus_get_sync(gio::BusType::System, gio::Cancellable::NONE) {
        let args = glib::Variant::tuple_from_iter([tz_id.to_variant(), true.to_variant()]);
        match conn.call_sync(
            Some(TIMEDATE_DEST),
            TIMEDATE_PATH,
            TIMEDATE_IFACE,
            "SetTimezone",
            Some(&args),
            None,
            gio::DBusCallFlags::ALLOW_INTERACTIVE_AUTHORIZATION,
            60_000,
            gio::Cancellable::NONE,
        ) {
            Ok(_) => return Ok(()),
            Err(err) => {
                let msg = err.to_string();
                if is_cancelled_error(&msg) {
                    return Err("Authorization was cancelled.".to_string());
                }
                return Err(format!("Failed to change time zone: {msg}"));
            }
        }
    }

    run_timedatectl(&["set-timezone", tz_id])
}

/// Loads available IANA time zones from `/usr/share/zoneinfo/zone1970.tab`.
pub fn list_timezones() -> Result<Vec<TimeZoneEntry>, String> {
    let content = std::fs::read_to_string("/usr/share/zoneinfo/zone1970.tab")
        .or_else(|_| std::fs::read_to_string("/usr/share/zoneinfo/zone.tab"))
        .map_err(|err| format!("Could not read system time zone database: {err}"))?;

    let now_utc = glib::DateTime::now_utc().ok();
    let mut entries = Vec::new();
    let mut seen = std::collections::BTreeSet::new();

    for line in content.lines() {
        let line = line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let Some(tz_id) = line.split_whitespace().nth(2) else {
            continue;
        };
        if !seen.insert(tz_id.to_string()) {
            continue;
        }
        entries.push(build_tz_entry(tz_id, now_utc.as_ref()));
    }

    entries.sort_by(|a, b| {
        a.region
            .to_lowercase()
            .cmp(&b.region.to_lowercase())
            .then_with(|| a.city.to_lowercase().cmp(&b.city.to_lowercase()))
    });
    Ok(entries)
}

/// Formats a single IANA time zone ID into a `TimeZoneEntry` with live UTC offset.
pub fn describe_timezone(tz_id: &str) -> TimeZoneEntry {
    let now_utc = glib::DateTime::now_utc().ok();
    build_tz_entry(tz_id, now_utc.as_ref())
}

fn build_tz_entry(tz_id: &str, now_utc: Option<&glib::DateTime>) -> TimeZoneEntry {
    let (region, city_raw) = match tz_id.split_once('/') {
        Some((r, rest)) => (r.replace('_', " "), rest.to_string()),
        None => (String::new(), tz_id.to_string()),
    };
    let city = city_raw.replace('/', " / ").replace('_', " ");

    let offset_label = now_utc
        .and_then(|utc| {
            let tz = glib::TimeZone::new(Some(tz_id));
            let local = utc.to_timezone(&tz).ok()?;
            let secs = local.utc_offset().as_seconds();
            let sign = if secs >= 0 { '+' } else { '-' };
            let abs = secs.unsigned_abs();
            let hours = abs / 3600;
            let mins = (abs % 3600) / 60;
            Some(format!("UTC{sign}{hours:02}:{mins:02}"))
        })
        .unwrap_or_else(|| "UTC".to_string());

    TimeZoneEntry {
        id: tz_id.to_string(),
        region,
        city,
        offset_label,
    }
}

fn fallback_timezone() -> Option<String> {
    if let Ok(target) = std::fs::read_link("/etc/localtime") {
        let s = target.to_string_lossy();
        if let Some((_, tz)) = s.split_once("/zoneinfo/") {
            if !tz.is_empty() {
                return Some(tz.to_string());
            }
        }
    }
    std::fs::read_to_string("/etc/timezone")
        .ok()
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty())
}

fn run_timedatectl(args: &[&str]) -> Result<(), String> {
    let output = Command::new("timedatectl")
        .args(args)
        .output()
        .map_err(|err| format!("Could not run timedatectl: {err}"))?;
    if output.status.success() {
        return Ok(());
    }
    let stderr = String::from_utf8_lossy(&output.stderr).trim().to_string();
    if is_cancelled_error(&stderr) {
        return Err("Authorization was cancelled.".to_string());
    }
    Err(if stderr.is_empty() {
        "System time operation failed or permission was denied.".to_string()
    } else {
        stderr
    })
}

fn is_cancelled_error(msg: &str) -> bool {
    let lower = msg.to_lowercase();
    lower.contains("cancel")
        || lower.contains("dismissed")
        || lower.contains("not authorized")
        || lower.contains("interactive authorization required")
}

// --- D-Bus helpers ---

fn dbus_get_string(conn: &gio::DBusConnection, prop: &str) -> Option<String> {
    let args = glib::Variant::tuple_from_iter([TIMEDATE_IFACE.to_variant(), prop.to_variant()]);
    let reply = conn
        .call_sync(
            Some(TIMEDATE_DEST),
            TIMEDATE_PATH,
            DBUS_PROPS_IFACE,
            "Get",
            Some(&args),
            None,
            gio::DBusCallFlags::NONE,
            5000,
            gio::Cancellable::NONE,
        )
        .ok()?;
    let inner = reply.child_value(0).as_variant()?;
    inner.str().map(str::to_owned)
}

fn dbus_get_bool(conn: &gio::DBusConnection, prop: &str) -> Option<bool> {
    let args = glib::Variant::tuple_from_iter([TIMEDATE_IFACE.to_variant(), prop.to_variant()]);
    let reply = conn
        .call_sync(
            Some(TIMEDATE_DEST),
            TIMEDATE_PATH,
            DBUS_PROPS_IFACE,
            "Get",
            Some(&args),
            None,
            gio::DBusCallFlags::NONE,
            5000,
            gio::Cancellable::NONE,
        )
        .ok()?;
    let inner = reply.child_value(0).as_variant()?;
    inner.get::<bool>()
}

fn dbus_service_exists(conn: &gio::DBusConnection, bus_name: &str) -> bool {
    let args = glib::Variant::tuple_from_iter([bus_name.to_variant()]);
    let has_owner = conn
        .call_sync(
            Some("org.freedesktop.DBus"),
            "/org/freedesktop/DBus",
            "org.freedesktop.DBus",
            "NameHasOwner",
            Some(&args),
            None,
            gio::DBusCallFlags::NONE,
            2000,
            gio::Cancellable::NONE,
        )
        .ok()
        .and_then(|v| v.child_value(0).get::<bool>())
        .unwrap_or(false);
    if has_owner {
        return true;
    }
    conn.call_sync(
        Some("org.freedesktop.DBus"),
        "/org/freedesktop/DBus",
        "org.freedesktop.DBus",
        "ListActivatableNames",
        None,
        None,
        gio::DBusCallFlags::NONE,
        2000,
        gio::Cancellable::NONE,
    )
    .ok()
    .and_then(|reply| {
        let arr = reply.child_value(0);
        for i in 0..arr.n_children() {
            if arr.child_value(i).str() == Some(bus_name) {
                return Some(true);
            }
        }
        None
    })
    .unwrap_or(false)
}

#[cfg(test)]
mod pref_tests {
    use super::*;

    #[test]
    fn preferences_round_trip() {
        for prefs in [
            Prefs::default(),
            Prefs { clock: Some(ClockFormat::Hour12), first_day: Some(SATURDAY) },
        ] {
            assert_eq!(Prefs::parse(&prefs.serialize()), prefs);
        }
        // A file written before First Day of Week existed.
        assert_eq!(Prefs::parse("clock_format=24h\n").clock, Some(ClockFormat::Hour24));
    }

    #[test]
    fn reads_the_first_day_of_the_week() {
        assert_eq!(parse_first_day("first_weekday=1\nweek-1stday=19971130\n"), SUNDAY);
        assert_eq!(parse_first_day("first_weekday=2\nweek-1stday=19971130\n"), MONDAY);
        assert_eq!(parse_first_day("first_weekday=1\nweek-1stday=19971201\n"), MONDAY);
    }
}
