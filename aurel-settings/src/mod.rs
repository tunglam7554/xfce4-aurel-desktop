//! Page registry.
//!
//! To add a page:
//!   1. create `src/pages/<name>.rs` with `pub fn build(body: &gtk::Box)`
//!   2. add `mod <name>;` below
//!   3. point the page's `build:` in `PAGES` at `<name>::build`

mod about;
mod advanced;
mod appearance;
mod applications;
mod applications_config;
mod datetime;
mod datetime_config;
mod desktop;
mod desktop_config;
mod language;
mod language_config;
mod input_sources;
mod keyboard;
mod keyboard_config;
mod keyboard_shortcuts;
mod locale_lists;
mod mouse;
mod mouse_config;
mod notifications;
mod notifications_config;
mod region;
mod region_config;
pub use language_config::run_locale_helper;
mod placeholder;
mod power;
mod power_battery;
mod power_config;
mod power_dbus;
mod power_profiles;
mod sound;
mod sound_backend;
mod sound_pulse;
mod sound_system;
mod storage;
mod storage_config;
mod user;
mod user_config;

pub struct Page {
    pub id: &'static str,
    pub name: &'static str,
    pub icon: &'static str,
    pub group: &'static str,
    pub description: &'static str,
    /// Fills the scrollable page body and may register page navigation actions.
    pub build: fn(&gtk::Box, crate::widgets::PageHeader),
}

const DESC: &str = "Make this part of your desktop feel right.";

pub const PAGES: &[Page] = &[
    Page { id: "network", name: "Network", icon: "network-wireless-symbolic", group: "CONNECTIVITY", description: DESC, build: placeholder::build },
    Page { id: "bluetooth", name: "Bluetooth", icon: "bluetooth-symbolic", group: "CONNECTIVITY", description: DESC, build: placeholder::build },
    Page { id: "appearance", name: "Appearance", icon: "user-desktop-symbolic", group: "PERSONALIZATION", description: DESC, build: appearance::build },
    Page { id: "desktop", name: "Desktop", icon: "user-home-symbolic", group: "PERSONALIZATION", description: "", build: desktop::build },
    Page { id: "panel", name: "Panel", icon: "view-grid-symbolic", group: "PERSONALIZATION", description: DESC, build: placeholder::build },
    Page { id: "display", name: "Display", icon: "video-display-symbolic", group: "HARDWARE", description: DESC, build: placeholder::build },
    Page { id: "keyboard", name: "Keyboard", icon: "input-keyboard-symbolic", group: "HARDWARE", description: "", build: keyboard::build },
    Page { id: "mouse", name: "Mouse & Touchpad", icon: "input-mouse-symbolic", group: "HARDWARE", description: "", build: mouse::build },
    Page { id: "sound", name: "Sound", icon: "audio-volume-high-symbolic", group: "HARDWARE", description: "", build: sound::build },
    Page { id: "storage", name: "Storage", icon: "drive-harddisk-symbolic", group: "HARDWARE", description: "", build: storage::build },
    Page { id: "power", name: "Power", icon: "battery-good-symbolic", group: "HARDWARE", description: "", build: power::build },
    Page { id: "notifications", name: "Notifications", icon: "preferences-system-notifications-symbolic", group: "SYSTEM", description: "", build: notifications::build },
    Page { id: "applications", name: "Applications", icon: "applications-system-symbolic", group: "SYSTEM", description: "", build: applications::build },
    Page { id: "language", name: "Language & Region", icon: "preferences-desktop-locale-symbolic", group: "SYSTEM", description: "", build: language::build },
    Page { id: "datetime", name: "Date & Time", icon: "x-office-calendar-symbolic", group: "SYSTEM", description: "", build: datetime::build },
    Page { id: "user", name: "User", icon: "avatar-default-symbolic", group: "SYSTEM", description: "", build: user::build },
    Page { id: "advanced", name: "Advanced", icon: "preferences-system", group: "ADVANCED", description: "Open native XFCE tools for lower-level configuration.", build: advanced::build },
    Page { id: "about", name: "About", icon: "help-about-symbolic", group: "ABOUT", description: "Information about this device.", build: about::build },
];
