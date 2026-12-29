//! Battery information from UPower.

use crate::pages::power_dbus::{call, properties, proxy};
use gtk::gio;
use gtk::gio::prelude::*;
use gtk::glib;

const NAME: &str = "org.freedesktop.UPower";
const PATH: &str = "/org/freedesktop/UPower";
const DEVICE: &str = "org.freedesktop.UPower.Device";
const BATTERY: u32 = 2;

pub struct Battery {
    pub percent: f64,
    pub status: &'static str,
    /// Seconds until full or empty, when UPower can estimate it.
    pub remaining: Option<(i64, &'static str)>,
}

pub struct Monitor {
    display: gio::DBusProxy,
    _manager: gio::DBusProxy,
}

impl Monitor {
    /// Calls `changed` whenever UPower reports something new.
    pub fn new(changed: impl Fn() + Clone + 'static) -> Option<Self> {
        let path = format!("{PATH}/devices/DisplayDevice");
        let display = proxy(gio::BusType::System, NAME, &path, DEVICE)?;
        let manager = proxy(gio::BusType::System, NAME, PATH, NAME)?;
        let notify = changed.clone();
        display.connect_local("g-properties-changed", false, move |_| {
            notify();
            None
        });
        let notify = changed.clone();
        display.connect_notify_local(Some("g-name-owner"), move |_, _| notify());
        // Batteries being added or removed.
        manager.connect_local("g-signal", false, move |_| {
            changed();
            None
        });
        Some(Monitor { display, _manager: manager })
    }

    /// The combined battery, or `None` on a machine without one.
    pub fn battery(&self) -> Option<Battery> {
        let get = |name| self.display.cached_property(name);
        let flag = get("IsPresent").and_then(|v: glib::Variant| v.get::<bool>());
        let kind = get("Type").and_then(|v| v.get::<u32>());
        if self.display.name_owner().is_none() || flag != Some(true) || kind != Some(BATTERY) {
            return None;
        }
        let seconds = |name| get(name).and_then(|v| v.get::<i64>()).filter(|s| *s > 0);
        let state = get("State").and_then(|v| v.get::<u32>()).unwrap_or(0);
        let (status, remaining) = match state {
            1 => ("Charging", seconds("TimeToFull").map(|s| (s, "until full"))),
            2 => ("Discharging", seconds("TimeToEmpty").map(|s| (s, "remaining"))),
            3 => ("Empty", None),
            4 => ("Fully charged", None),
            5 | 6 => ("Not charging", None),
            _ => ("Status unknown", None),
        };
        Some(Battery {
            percent: get("Percentage").and_then(|v| v.get::<f64>())?,
            status,
            remaining,
        })
    }
}

/// One recorded charge level.
#[derive(Clone, Copy)]
pub struct Sample {
    /// Unix time in seconds.
    pub time: u32,
    pub percent: f64,
    pub charging: bool,
}

/// How much history the chart shows, in seconds.
pub const SPAN: u32 = 24 * 60 * 60;

#[derive(Default)]
pub struct Details {
    /// Lowest health (full capacity against design) of the system batteries.
    pub health: Option<f64>,
    /// Oldest first, for the first system battery.
    pub history: Vec<Sample>,
}

/// Reads what only the individual batteries provide. Blocks.
pub fn details() -> Details {
    let mut details = Details::default();
    let Ok(reply) = call(gio::BusType::System, NAME, PATH, NAME, "EnumerateDevices", None) else {
        return details;
    };
    for device in reply.child_value(0).iter() {
        let Some(path) = device.str() else { continue };
        let Some(p) = properties(NAME, path, DEVICE) else { continue };
        if p.get("Type").and_then(|v| v.get::<u32>()) != Some(BATTERY)
            || p.get("PowerSupply").and_then(|v| v.get::<bool>()) != Some(true)
        {
            continue;
        }
        // Some firmware reports 0 or nonsense.
        if let Some(health) = p
            .get("Capacity")
            .and_then(|v| v.get::<f64>())
            .filter(|c| *c > 0.0 && *c <= 100.0)
        {
            details.health = Some(details.health.map_or(health, |h| h.min(health)));
        }
        if details.history.is_empty() {
            details.history = history(path);
        }
    }
    details
}

fn history(path: &str) -> Vec<Sample> {
    let parameters = ("charge", SPAN, 200u32).to_variant();
    let Ok(reply) = call(gio::BusType::System, NAME, path, DEVICE, "GetHistory", Some(parameters))
    else {
        return Vec::new();
    };
    let mut samples: Vec<Sample> = reply
        .child_value(0)
        .iter()
        .filter_map(|item| item.get::<(u32, f64, u32)>())
        // State 0 is "unknown": UPower uses it to mark gaps.
        .filter(|(_, _, state)| *state != 0)
        .map(|(time, percent, state)| Sample {
            time,
            percent,
            charging: matches!(state, 1 | 4 | 5),
        })
        .collect();
    samples.sort_by_key(|sample| sample.time);
    samples
}
