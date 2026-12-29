//! XFCE Power Manager settings, and what systemd-logind supports.

use crate::pages::power_dbus::{call, properties};
use gtk::gio;
use gtk::gio::prelude::*;
use std::collections::HashMap;
use std::process::Command;

pub const CHANNEL: &str = "xfce4-power-manager";
const PREFIX: &str = "/xfce4-power-manager/";
const LOGIND: &str = "org.freedesktop.login1";
const LOGIND_PATH: &str = "/org/freedesktop/login1";
const MANAGER: &str = "org.freedesktop.login1.Manager";

// XfpmShutdownRequest values.
pub const NOTHING: &str = "0";
pub const SUSPEND: &str = "1";
pub const HIBERNATE: &str = "2";
pub const ASK: &str = "3";
pub const POWER_OFF: &str = "4";
pub const HYBRID_SLEEP: &str = "5";
// XfpmLidTriggerAction values.
pub const LID_DISPLAY_OFF: &str = "0";
pub const LID_SUSPEND: &str = "1";
pub const LID_HIBERNATE: &str = "2";
pub const LID_LOCK: &str = "3";
pub const LID_NOTHING: &str = "4";
pub const LID_HYBRID_SLEEP: &str = "5";
pub const LID_POWER_OFF: &str = "6";

#[derive(Default)]
pub struct Settings {
    /// XFCE Power Manager is running and Xfconf answers.
    pub available: bool,
    values: HashMap<String, String>,
    pub can_suspend: bool,
    pub can_hibernate: bool,
    pub can_power_off: bool,
    pub can_hybrid_sleep: bool,
    pub has_lid: bool,
    /// The inactivity value meaning "never" in the installed release.
    pub never: Option<&'static str>,
    /// logind's `HandlePowerKey`, used when XFCE leaves the key to it.
    pub logind_power_key: Option<String>,
}

impl Settings {
    pub fn get(&self, key: &str) -> Option<&str> {
        self.values.get(key).map(String::as_str)
    }
}

fn xfconf(args: &[&str]) -> Option<String> {
    let out = Command::new("xfconf-query").args(args).env("LC_ALL", "C.UTF-8").output().ok()?;
    out.status.success().then(|| String::from_utf8_lossy(&out.stdout).into_owned())
}

/// Parses `xfconf-query -l -v`.
fn parse(list: &str) -> HashMap<String, String> {
    list.lines()
        .filter_map(|line| line.strip_prefix(PREFIX)?.split_once(char::is_whitespace))
        .map(|(key, value)| (key.to_owned(), value.trim().to_owned()))
        .collect()
}

fn supported(method: &str) -> bool {
    call(gio::BusType::System, LOGIND, LOGIND_PATH, MANAGER, method, None)
        .ok()
        .and_then(|reply| reply.child_value(0).get::<String>())
        // "challenge" means allowed after authentication.
        .is_some_and(|answer| answer == "yes" || answer == "challenge")
}

/// XFCE Power Manager used 14 minutes for "never" before 4.19, and 0 since.
fn never_value(version: &str) -> Option<&'static str> {
    let release = version.split_whitespace().find_map(|word| {
        let mut parts = word.split('.');
        Some((parts.next()?.parse::<u32>().ok()?, parts.next()?.parse::<u32>().ok()?))
    })?;
    Some(if release >= (4, 19) { "0" } else { "14" })
}

/// Blocks.
pub fn read() -> Settings {
    let running = call(
        gio::BusType::Session,
        "org.freedesktop.DBus",
        "/org/freedesktop/DBus",
        "org.freedesktop.DBus",
        "NameHasOwner",
        Some(("org.xfce.PowerManager",).to_variant()),
    )
    .ok()
    .and_then(|reply| reply.child_value(0).get::<bool>())
    .unwrap_or(false);
    // `-l` alone lists channels and works even before anything was saved.
    let xfconf_works = xfconf(&["-l"]).is_some();
    Settings {
        available: running && xfconf_works,
        values: parse(&xfconf(&["-c", CHANNEL, "-l", "-v"]).unwrap_or_default()),
        can_suspend: supported("CanSuspend"),
        can_hibernate: supported("CanHibernate"),
        can_power_off: supported("CanPowerOff"),
        can_hybrid_sleep: supported("CanHybridSleep"),
        has_lid: properties(
            "org.freedesktop.UPower",
            "/org/freedesktop/UPower",
            "org.freedesktop.UPower",
        )
        .and_then(|p| p.get("LidIsPresent")?.get::<bool>())
        .unwrap_or(false),
        never: Command::new("xfce4-power-manager")
            .arg("--version")
            .env("LC_ALL", "C.UTF-8")
            .output()
            .ok()
            .and_then(|out| never_value(&String::from_utf8_lossy(&out.stdout))),
        logind_power_key: properties(LOGIND, LOGIND_PATH, MANAGER)
            .and_then(|p| p.get("HandlePowerKey")?.get::<String>()),
    }
}

/// Saves one setting and checks that it was kept. Blocks.
pub fn set(key: &str, kind: &str, value: &str) -> Result<(), String> {
    let property = format!("{PREFIX}{key}");
    let saved = xfconf(&["-c", CHANNEL, "-p", &property, "-n", "-t", kind, "-s", value]).is_some()
        && xfconf(&["-c", CHANNEL, "-p", &property]).is_some_and(|now| now.trim() == value);
    saved
        .then_some(())
        .ok_or_else(|| "XFCE did not save the setting. It may be locked by your administrator.".to_owned())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn picks_the_never_value_by_release() {
        assert_eq!(never_value("xfce4-power-manager 4.18.4"), Some("14"));
        assert_eq!(never_value("This is xfce4-power-manager version 4.20.0 build"), Some("0"));
        assert_eq!(never_value("no version"), None);
    }

    #[test]
    fn parses_xfconf_listing() {
        let values = parse("/xfce4-power-manager/inactivity-on-ac    14\n/other/x  1\n");
        assert_eq!(values.get("inactivity-on-ac").map(String::as_str), Some("14"));
        assert_eq!(values.len(), 1);
    }
}
