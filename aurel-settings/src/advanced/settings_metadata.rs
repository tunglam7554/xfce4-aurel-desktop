//! Curated fallbacks for tools whose desktop entries are incomplete, keyed by
//! executable name. Listing a tool here never makes it appear: it must still be
//! installed and have a visible desktop entry.

pub struct Metadata {
    pub command: &'static str,
    pub name: &'static str,
    pub description: &'static str,
    pub icon: &'static str,
    pub keywords: &'static [&'static str],
}

pub const DEFAULT_ICON: &str = "preferences-system";

/// Executable names to leave off the page. Empty: every tool is listed.
/// Add names here to hide tools, e.g. "xfdesktop-settings".
pub const HIDDEN_COMMANDS: &[&str] = &[];

macro_rules! tool {
    ($command:literal, $name:literal, $description:literal, $icon:literal, [$($keyword:literal),*]) => {
        Metadata {
            command: $command,
            name: $name,
            description: $description,
            icon: $icon,
            keywords: &[$($keyword),*],
        }
    };
}

const REGISTRY: &[Metadata] = &[
    tool!("xfce4-settings-manager", "Settings Manager", "All XFCE settings in one window", "preferences-system", ["xfce"]),
    tool!("xfdesktop-settings", "Desktop", "Wallpaper, desktop menus and icons", "preferences-desktop-wallpaper", ["wallpaper", "menu", "icons"]),
    tool!("xfce4-display-settings", "Display", "Configure screens and monitor layout", "video-display", ["monitor", "resolution", "screen"]),
    tool!("xfce4-mouse-settings", "Mouse and Touchpad", "Configure pointer devices", "input-mouse", ["pointer", "cursor", "scroll"]),
    tool!("xfce4-keyboard-settings", "Keyboard", "Keyboard behavior, shortcuts and layouts", "input-keyboard", ["shortcut", "layout", "repeat"]),
    tool!("xfce4-appearance-settings", "Appearance", "Themes, icons and fonts", "preferences-desktop-theme", ["theme", "font", "dpi"]),
    tool!("xfwm4-settings", "Window Manager", "Window style, focus and shortcuts", "preferences-system-windows", ["window", "focus", "xfwm"]),
    tool!("xfwm4-tweaks-settings", "Window Manager Tweaks", "Fine-tune window behavior and compositing", "preferences-system-windows", ["compositor", "window", "snap"]),
    tool!("xfwm4-workspace-settings", "Workspaces", "Number and names of workspaces", "preferences-desktop", ["workspace", "virtual desktop"]),
    tool!("xfce4-session-settings", "Session and Startup", "Login behavior and startup applications", "preferences-system", ["autostart", "login", "logout"]),
    tool!("xfce4-power-manager-settings", "Power Manager", "Power saving, suspend and battery", "battery", ["sleep", "battery", "lid"]),
    tool!("xfce4-notifyd-config", "Notifications", "Notification appearance and behavior", "preferences-system-notifications", ["do not disturb", "alerts"]),
    tool!("xfce4-mime-settings", "Preferred Applications", "Default applications and file types", "preferences-desktop-default-applications", ["mime", "default", "browser"]),
    tool!("xfce4-settings-editor", "Settings Editor", "Edit Xfconf values directly", "preferences-system", ["xfconf", "advanced"]),
    tool!("xfce4-accessibility-settings", "Accessibility", "Keyboard and mouse assistance", "preferences-desktop-accessibility", ["sticky keys", "slow keys"]),
    tool!("xfce4-color-settings", "Color Profiles", "Manage device color profiles", "preferences-color", ["icc", "calibration"]),
];

pub fn lookup(command: &str) -> Option<&'static Metadata> {
    REGISTRY.iter().find(|entry| entry.command == command)
}
