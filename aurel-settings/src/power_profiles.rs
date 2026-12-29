//! Power profiles from power-profiles-daemon.

use crate::pages::power_dbus::{call, proxy, PROPERTIES};
use gtk::gio;
use gtk::gio::prelude::*;
use gtk::glib;
use std::collections::HashMap;

/// Current and legacy bus names, each with its object path.
const SERVICES: [(&str, &str); 2] = [
    ("org.freedesktop.UPower.PowerProfiles", "/org/freedesktop/UPower/PowerProfiles"),
    ("net.hadess.PowerProfiles", "/net/hadess/PowerProfiles"),
];

pub struct Profiles {
    proxy: gio::DBusProxy,
    service: (&'static str, &'static str),
}

impl Profiles {
    pub fn new(changed: impl Fn() + Clone + 'static) -> Option<Self> {
        let (proxy, service) = SERVICES.iter().find_map(|&(name, path)| {
            Some((proxy(gio::BusType::System, name, path, name)?, (name, path)))
        })?;
        let notify = changed.clone();
        proxy.connect_local("g-properties-changed", false, move |_| {
            notify();
            None
        });
        proxy.connect_notify_local(Some("g-name-owner"), move |_, _| changed());
        Some(Profiles { proxy, service })
    }

    pub fn service(&self) -> (&'static str, &'static str) {
        self.service
    }

    /// Supported profile ids; empty when the daemon is gone.
    pub fn available(&self) -> Vec<String> {
        if self.proxy.name_owner().is_none() {
            return Vec::new();
        }
        self.proxy
            .cached_property("Profiles")
            .map(|list| {
                list.iter()
                    .filter_map(|item| item.get::<HashMap<String, glib::Variant>>())
                    .filter_map(|item| item.get("Profile")?.get::<String>())
                    .collect()
            })
            .unwrap_or_default()
    }

    pub fn active(&self) -> Option<String> {
        self.proxy.cached_property("ActiveProfile")?.get()
    }
}

/// Switches profile. Blocks.
pub fn set_active((name, path): (&str, &str), profile: &str) -> Result<(), String> {
    let parameters = (name, "ActiveProfile", profile.to_variant()).to_variant();
    call(gio::BusType::System, name, path, PROPERTIES, "Set", Some(parameters)).map(|_| ())
}
