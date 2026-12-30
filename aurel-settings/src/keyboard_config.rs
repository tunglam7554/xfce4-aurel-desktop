//! Keyboard typing settings (`keyboards` Xfconf channel) and
//! XFCE keyboard shortcuts (`xfce4-keyboard-shortcuts` Xfconf channel).

use gtk::gdk;
use gtk::gio;
use gtk::glib;
use gtk::glib::translate::IntoGlib;
use std::collections::{BTreeMap, HashSet};
use std::ffi::{c_char, c_void, CStr, CString};
use std::rc::Rc;

const KEYBOARDS_CHANNEL: &str = "keyboards";
const PROP_KEY_REPEAT: &str = "/Default/KeyRepeat";
const PROP_REPEAT_DELAY: &str = "/Default/KeyRepeat/Delay";
const PROP_REPEAT_RATE: &str = "/Default/KeyRepeat/Rate";

const SHORTCUTS_CHANNEL: &str = "xfce4-keyboard-shortcuts";
const DEFAULT_SHORTCUTS_XML: &str =
    "/etc/xdg/xfce4/xfconf/xfce-perchannel-xml/xfce4-keyboard-shortcuts.xml";

#[link(name = "xfconf-0")]
extern "C" {
    fn xfconf_init(error: *mut *mut glib::ffi::GError) -> glib::ffi::gboolean;
    fn xfconf_channel_get(name: *const c_char) -> *mut c_void;
    fn xfconf_channel_get_bool(channel: *mut c_void, property: *const c_char, default: i32) -> i32;
    fn xfconf_channel_set_bool(channel: *mut c_void, property: *const c_char, value: i32) -> i32;
    fn xfconf_channel_get_int(channel: *mut c_void, property: *const c_char, default: i32) -> i32;
    fn xfconf_channel_set_int(channel: *mut c_void, property: *const c_char, value: i32) -> i32;
    fn xfconf_channel_set_string(
        channel: *mut c_void,
        property: *const c_char,
        value: *const c_char,
    ) -> i32;
    fn xfconf_channel_reset_property(
        channel: *mut c_void,
        property: *const c_char,
        recursive: i32,
    );
    fn xfconf_channel_get_properties(
        channel: *mut c_void,
        property_base: *const c_char,
    ) -> *mut c_void;
}

extern "C" {
    fn g_hash_table_foreach(
        hash_table: *mut c_void,
        func: unsafe extern "C" fn(*mut c_void, *mut c_void, *mut c_void),
        user_data: *mut c_void,
    );
    fn g_hash_table_destroy(hash_table: *mut c_void);
    fn g_value_get_string(value: *const c_void) -> *const c_char;
}

fn channel(name: &str) -> Option<*mut c_void> {
    unsafe {
        if xfconf_init(std::ptr::null_mut()) == 0 {
            return None;
        }
        let cname = CString::new(name).ok()?;
        let ch = xfconf_channel_get(cname.as_ptr());
        if ch.is_null() {
            None
        } else {
            Some(ch)
        }
    }
}

/// Typing repeat configuration.
#[derive(Clone, Copy, Debug)]
pub struct TypingConfig {
    pub supported: bool,
    pub repeat_enabled: bool,
    pub delay_ms: u32,
    pub rate_cps: u32,
}

impl Default for TypingConfig {
    fn default() -> Self {
        Self {
            supported: false,
            repeat_enabled: true,
            delay_ms: 500,
            rate_cps: 25,
        }
    }
}

pub fn load_typing_config() -> TypingConfig {
    let Some(ch) = channel(KEYBOARDS_CHANNEL) else {
        return TypingConfig::default();
    };
    let (Ok(p_rep), Ok(p_del), Ok(p_rate)) = (
        CString::new(PROP_KEY_REPEAT),
        CString::new(PROP_REPEAT_DELAY),
        CString::new(PROP_REPEAT_RATE),
    ) else {
        return TypingConfig::default();
    };
    unsafe {
        let repeat_enabled = xfconf_channel_get_bool(ch, p_rep.as_ptr(), 1) != 0;
        let delay_ms = xfconf_channel_get_int(ch, p_del.as_ptr(), 500).clamp(100, 1500) as u32;
        let rate_cps = xfconf_channel_get_int(ch, p_rate.as_ptr(), 25).clamp(5, 100) as u32;
        TypingConfig {
            supported: true,
            repeat_enabled,
            delay_ms,
            rate_cps,
        }
    }
}

pub fn set_repeat_enabled(enabled: bool) -> Result<(), String> {
    let ch = channel(KEYBOARDS_CHANNEL)
        .ok_or_else(|| "Xfconf keyboard service is unavailable.".to_owned())?;
    let prop = CString::new(PROP_KEY_REPEAT).map_err(|_| "Invalid property.".to_owned())?;
    let ok = unsafe { xfconf_channel_set_bool(ch, prop.as_ptr(), i32::from(enabled)) != 0 };
    if ok {
        Ok(())
    } else {
        Err("Failed to update Repeat Keys setting.".to_owned())
    }
}

pub fn set_repeat_delay(delay_ms: u32) -> Result<(), String> {
    let ch = channel(KEYBOARDS_CHANNEL)
        .ok_or_else(|| "Xfconf keyboard service is unavailable.".to_owned())?;
    let prop = CString::new(PROP_REPEAT_DELAY).map_err(|_| "Invalid property.".to_owned())?;
    let val = delay_ms.clamp(100, 1500) as i32;
    let ok = unsafe { xfconf_channel_set_int(ch, prop.as_ptr(), val) != 0 };
    if ok {
        Ok(())
    } else {
        Err("Failed to update Repeat Delay.".to_owned())
    }
}

pub fn set_repeat_rate(rate_cps: u32) -> Result<(), String> {
    let ch = channel(KEYBOARDS_CHANNEL)
        .ok_or_else(|| "Xfconf keyboard service is unavailable.".to_owned())?;
    let prop = CString::new(PROP_REPEAT_RATE).map_err(|_| "Invalid property.".to_owned())?;
    let val = rate_cps.clamp(5, 100) as i32;
    let ok = unsafe { xfconf_channel_set_int(ch, prop.as_ptr(), val) != 0 };
    if ok {
        Ok(())
    } else {
        Err("Failed to update Repeat Speed.".to_owned())
    }
}

pub fn watch_xfconf_channel(
    channel_name: &str,
    on_change: Rc<dyn Fn()>,
) -> Option<Box<dyn std::any::Any>> {
    let conn = gio::bus_get_sync(gio::BusType::Session, gio::Cancellable::NONE).ok()?;
    let ch_owned = channel_name.to_owned();
    let cb1 = on_change.clone();
    let sub_changed = conn.signal_subscribe(
        Some("org.xfce.Xfconf"),
        Some("org.xfce.Xfconf"),
        Some("PropertyChanged"),
        Some("/org/xfce/Xfconf"),
        Some(&ch_owned),
        gio::DBusSignalFlags::NONE,
        move |_, _, _, _, _, _| {
            cb1();
        },
    );
    let sub_removed = conn.signal_subscribe(
        Some("org.xfce.Xfconf"),
        Some("org.xfce.Xfconf"),
        Some("PropertyRemoved"),
        Some("/org/xfce/Xfconf"),
        Some(&ch_owned),
        gio::DBusSignalFlags::NONE,
        move |_, _, _, _, _, _| {
            on_change();
        },
    );
    Some(Box::new((conn, sub_changed, sub_removed)))
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ShortcutScope {
    Commands,
    WindowManager,
}

impl ShortcutScope {
    pub fn custom_prefix(self) -> &'static str {
        match self {
            Self::Commands => "/commands/custom/",
            Self::WindowManager => "/xfwm4/custom/",
        }
    }

    pub fn source_label(self) -> &'static str {
        match self {
            Self::Commands => "XFCE Command",
            Self::WindowManager => "XFCE Window Manager",
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub enum ShortcutCategory {
    Applications,
    Navigation,
    Windows,
    Workspaces,
    System,
}

impl ShortcutCategory {
    pub fn title(self) -> &'static str {
        match self {
            Self::Applications => "Applications",
            Self::Navigation => "Navigation",
            Self::Windows => "Windows",
            Self::Workspaces => "Workspaces",
            Self::System => "System",
        }
    }
}

#[derive(Clone, Debug)]
pub struct KeyboardShortcut {
    pub id: String,
    pub property_path: String,
    pub scope: ShortcutScope,
    pub category: ShortcutCategory,
    pub action_value: String,
    pub label: String,
    pub accelerator: String,
    pub is_custom: bool,
}

pub fn load_shortcuts() -> Result<Vec<KeyboardShortcut>, String> {
    let ch = channel(SHORTCUTS_CHANNEL)
        .ok_or_else(|| "XFCE keyboard shortcuts service is unavailable.".to_owned())?;

    let cmd_props = read_string_properties(ch, "/commands");
    let wm_props = read_string_properties(ch, "/xfwm4");

    let mut result = Vec::new();
    collect_scope_shortcuts(ShortcutScope::Commands, &cmd_props, &mut result);
    collect_scope_shortcuts(ShortcutScope::WindowManager, &wm_props, &mut result);

    if result.is_empty() {
        // Fallback to system default XML if Xfconf hasn't populated defaults yet.
        if let Ok(xml) = std::fs::read_to_string(DEFAULT_SHORTCUTS_XML) {
            parse_default_xml(&xml, &mut result);
        }
    }

    result.sort_by(|a, b| {
        a.category
            .cmp(&b.category)
            .then_with(|| a.label.cmp(&b.label))
    });
    Ok(result)
}

fn collect_scope_shortcuts(
    scope: ShortcutScope,
    props: &BTreeMap<String, String>,
    out: &mut Vec<KeyboardShortcut>,
) {
    let custom_prefix = scope.custom_prefix();
    let default_prefix = match scope {
        ShortcutScope::Commands => "/commands/default/",
        ShortcutScope::WindowManager => "/xfwm4/default/",
    };

    let has_custom = props.keys().any(|k| {
        k.starts_with(custom_prefix) && k != &format!("{custom_prefix}override")
    });
    let active_prefix = if has_custom { custom_prefix } else { default_prefix };

    for (path, val) in props {
        let Some(accel) = path.strip_prefix(active_prefix) else {
            continue;
        };
        if accel.is_empty() || accel.contains('/') || accel == "override" || val.is_empty() {
            continue;
        }
        let (category, label) = classify_shortcut(scope, val);
        out.push(KeyboardShortcut {
            id: path.clone(),
            property_path: path.clone(),
            scope,
            category,
            action_value: val.clone(),
            label,
            accelerator: accel.to_owned(),
            is_custom: has_custom,
        });
    }
}

fn read_string_properties(ch: *mut c_void, base: &str) -> BTreeMap<String, String> {
    let mut map = BTreeMap::new();
    let Ok(cbase) = CString::new(base) else {
        return map;
    };
    let table = unsafe { xfconf_channel_get_properties(ch, cbase.as_ptr()) };
    if table.is_null() {
        return map;
    }
    unsafe {
        g_hash_table_foreach(
            table,
            collect_string_prop,
            (&mut map as *mut BTreeMap<String, String>).cast(),
        );
        g_hash_table_destroy(table);
    }
    map
}

unsafe extern "C" fn collect_string_prop(
    key: *mut c_void,
    value: *mut c_void,
    user_data: *mut c_void,
) {
    if key.is_null() || value.is_null() || user_data.is_null() {
        return;
    }
    // Check GType == G_TYPE_STRING before calling g_value_get_string to avoid GLib warnings
    // on boolean properties such as `startup-notify`.
    let g_type = *(value as *const glib::ffi::GType);
    if g_type != glib::types::Type::STRING.into_glib() {
        return;
    }
    let key_str = CStr::from_ptr(key.cast()).to_string_lossy().into_owned();
    let raw = g_value_get_string(value);
    if raw.is_null() {
        return;
    }
    let val_str = CStr::from_ptr(raw).to_string_lossy().into_owned();
    let map = &mut *(user_data as *mut BTreeMap<String, String>);
    map.insert(key_str, val_str);
}

fn parse_default_xml(xml: &str, out: &mut Vec<KeyboardShortcut>) {
    let mut scope: Option<ShortcutScope> = None;
    let mut in_default = false;
    for raw in xml.lines() {
        let line = raw.trim();
        if line.contains("<property name=\"commands\"") {
            scope = Some(ShortcutScope::Commands);
            in_default = false;
        } else if line.contains("<property name=\"xfwm4\"") {
            scope = Some(ShortcutScope::WindowManager);
            in_default = false;
        } else if line.contains("<property name=\"default\"") {
            in_default = true;
        } else if line == "</property>" && in_default {
            in_default = false;
        } else if in_default {
            if let (Some(sc), Some((accel, val))) = (scope, parse_xml_prop(line)) {
                if !accel.is_empty() && !val.is_empty() {
                    let (category, label) = classify_shortcut(sc, &val);
                    let path = format!("{}{accel}", sc.custom_prefix());
                    out.push(KeyboardShortcut {
                        id: path.clone(),
                        property_path: path,
                        scope: sc,
                        category,
                        action_value: val,
                        label,
                        accelerator: accel,
                        is_custom: false,
                    });
                }
            }
        }
    }
}

fn parse_xml_prop(line: &str) -> Option<(String, String)> {
    if !line.starts_with("<property ") || !line.contains("type=\"string\"") {
        return None;
    }
    let name = extract_attr(line, "name")?;
    let val = extract_attr(line, "value")?;
    Some((
        name.replace("&lt;", "<").replace("&gt;", ">"),
        val.replace("&amp;", "&"),
    ))
}

fn extract_attr(line: &str, attr: &str) -> Option<String> {
    let pat = format!("{attr}=\"");
    let start = line.find(&pat)? + pat.len();
    let end = line[start..].find('"')? + start;
    Some(line[start..end].to_owned())
}

pub fn set_shortcut(shortcut: &KeyboardShortcut, new_accel: &str) -> Result<(), String> {
    let ch = channel(SHORTCUTS_CHANNEL)
        .ok_or_else(|| "XFCE keyboard shortcuts service is unavailable.".to_owned())?;

    // Ensure custom override flag is enabled so XFCE applies custom bindings.
    let override_prop = format!("{}override", shortcut.scope.custom_prefix());
    if let Ok(c_ov) = CString::new(override_prop) {
        unsafe {
            xfconf_channel_set_bool(ch, c_ov.as_ptr(), 1);
        }
    }

    if shortcut.is_custom && shortcut.property_path.starts_with(shortcut.scope.custom_prefix()) {
        if let Ok(c_old) = CString::new(shortcut.property_path.as_str()) {
            unsafe {
                xfconf_channel_reset_property(ch, c_old.as_ptr(), 0);
            }
        }
    }

    let new_path = format!("{}{new_accel}", shortcut.scope.custom_prefix());
    let c_new = CString::new(new_path).map_err(|_| "Invalid shortcut path.".to_owned())?;
    let c_val = CString::new(shortcut.action_value.as_str())
        .map_err(|_| "Invalid shortcut action.".to_owned())?;
    let ok = unsafe { xfconf_channel_set_string(ch, c_new.as_ptr(), c_val.as_ptr()) != 0 };
    if ok {
        Ok(())
    } else {
        Err("Failed to save keyboard shortcut in Xfconf.".to_owned())
    }
}

pub fn reset_shortcuts() -> Result<(), String> {
    let ch = channel(SHORTCUTS_CHANNEL)
        .ok_or_else(|| "XFCE keyboard shortcuts service is unavailable.".to_owned())?;
    for path in ["/commands/custom", "/xfwm4/custom"] {
        let cpath = CString::new(path).map_err(|_| "Invalid property path.".to_owned())?;
        unsafe {
            xfconf_channel_reset_property(ch, cpath.as_ptr(), 1);
        }
    }
    Ok(())
}

pub fn find_conflict<'a>(
    shortcuts: &'a [KeyboardShortcut],
    new_accel: &str,
    exclude_id: &str,
) -> Option<&'a KeyboardShortcut> {
    let norm_new = normalize_accelerator(new_accel);
    shortcuts
        .iter()
        .find(|s| s.id != exclude_id && normalize_accelerator(&s.accelerator) == norm_new)
}

pub fn normalize_accelerator(accel: &str) -> String {
    accel
        .replace("<Control>", "<Primary>")
        .replace("<Ctrl>", "<Primary>")
        .to_lowercase()
}

pub fn format_accelerator_display(accel: &str) -> String {
    let mut parts = Vec::new();
    let mut rest = accel;
    while let Some(start) = rest.find('<') {
        if let Some(end) = rest[start..].find('>') {
            let token = &rest[start + 1..start + end];
            let label = match token {
                "Primary" | "Control" | "Ctrl" => "Ctrl",
                "Alt" | "Mod1" => "Alt",
                "Shift" => "Shift",
                "Super" | "Mod4" => "Super",
                other => other,
            };
            parts.push(label.to_owned());
            rest = &rest[start + end + 1..];
        } else {
            break;
        }
    }
    if !rest.is_empty() {
        let key_label = match rest {
            "space" => "Space".to_owned(),
            "Return" => "Enter".to_owned(),
            "Escape" => "Esc".to_owned(),
            "Prior" => "Page Up".to_owned(),
            "Next" => "Page Down".to_owned(),
            s if s.len() == 1 => s.to_uppercase(),
            s => s.to_owned(),
        };
        parts.push(key_label);
    }
    parts.join(" + ")
}

/// Converts a GDK keyval + modifier state into an XFCE accelerator string.
/// Returns `None` for bare modifier keys or unsupported keys.
pub fn key_event_to_accelerator(keyval: gdk::keys::Key, state: gdk::ModifierType) -> Option<String> {
    let raw = *keyval;
    // Ignore bare modifier key presses.
    if matches!(
        raw,
        0xffe1..=0xffee // Shift, Control, Caps, Meta, Alt, Super, Hyper
    ) {
        return None;
    }

    let mut mods = String::new();
    if state.contains(gdk::ModifierType::CONTROL_MASK) {
        mods.push_str("<Primary>");
    }
    if state.contains(gdk::ModifierType::SHIFT_MASK) {
        mods.push_str("<Shift>");
    }
    if state.contains(gdk::ModifierType::MOD1_MASK) {
        mods.push_str("<Alt>");
    }
    if state.intersects(gdk::ModifierType::SUPER_MASK | gdk::ModifierType::MOD4_MASK) {
        mods.push_str("<Super>");
    }

    let name = keyval.name()?;
    let key_str = name.as_str();
    if mods.is_empty() && !is_unmodified_shortcut_key(key_str) {
        return None;
    }
    Some(format!("{mods}{key_str}"))
}

fn is_unmodified_shortcut_key(key: &str) -> bool {
    key.starts_with("XF86")
        || key.starts_with('F') && key[1..].chars().all(|c| c.is_ascii_digit())
        || matches!(key, "Print" | "HomePage")
}

fn classify_shortcut(scope: ShortcutScope, action: &str) -> (ShortcutCategory, String) {
    match scope {
        ShortcutScope::Commands => classify_command(action),
        ShortcutScope::WindowManager => classify_wm_action(action),
    }
}

fn classify_command(cmd: &str) -> (ShortcutCategory, String) {
    let lower = cmd.to_lowercase();
    if lower.contains("terminal") {
        (ShortcutCategory::Applications, "Launch Terminal".to_owned())
    } else if lower.contains("webbrowser") {
        (ShortcutCategory::Applications, "Launch Web Browser".to_owned())
    } else if lower.contains("mailreader") {
        (ShortcutCategory::Applications, "Launch Mail Reader".to_owned())
    } else if lower.contains("thunar") {
        (ShortcutCategory::Applications, "Open File Manager".to_owned())
    } else if lower.contains("appfinder --collapsed") || lower.contains("appfinder -c") {
        (ShortcutCategory::Applications, "Run Program".to_owned())
    } else if lower.contains("appfinder") {
        (ShortcutCategory::Applications, "Application Finder".to_owned())
    } else if lower.contains("popup-applicationsmenu") || lower.contains("xfdesktop --menu") {
        (ShortcutCategory::Applications, "Applications Menu".to_owned())
    } else if lower.contains("screenshooter -w") {
        (ShortcutCategory::Applications, "Screenshot Active Window".to_owned())
    } else if lower.contains("screenshooter -r") {
        (ShortcutCategory::Applications, "Screenshot Region".to_owned())
    } else if lower.contains("screenshooter") {
        (ShortcutCategory::Applications, "Take Screenshot".to_owned())
    } else if lower.contains("taskmanager") {
        (ShortcutCategory::System, "Open Task Manager".to_owned())
    } else if lower.contains("xflock4") {
        (ShortcutCategory::System, "Lock Screen".to_owned())
    } else if lower.contains("session-logout") {
        (ShortcutCategory::System, "Log Out".to_owned())
    } else if lower.contains("display-settings") {
        (ShortcutCategory::System, "Display Settings".to_owned())
    } else if lower == "xkill" {
        (ShortcutCategory::System, "Force Quit Window (xkill)".to_owned())
    } else if lower == "orca" {
        (ShortcutCategory::System, "Toggle Screen Reader (Orca)".to_owned())
    } else {
        (ShortcutCategory::Applications, cmd.to_owned())
    }
}

fn classify_wm_action(action: &str) -> (ShortcutCategory, String) {
    if let Some(num) = action
        .strip_prefix("workspace_")
        .and_then(|s| s.strip_suffix("_key"))
    {
        return (
            ShortcutCategory::Workspaces,
            format!("Switch to Workspace {num}"),
        );
    }
    if let Some(num) = action
        .strip_prefix("move_window_workspace_")
        .and_then(|s| s.strip_suffix("_key"))
    {
        return (
            ShortcutCategory::Workspaces,
            format!("Move Window to Workspace {num}"),
        );
    }
    match action {
        "add_workspace_key" => (ShortcutCategory::Workspaces, "Add Workspace".to_owned()),
        "del_workspace_key" => (ShortcutCategory::Workspaces, "Remove Last Workspace".to_owned()),
        "up_workspace_key" => (ShortcutCategory::Workspaces, "Workspace Up".to_owned()),
        "down_workspace_key" => (ShortcutCategory::Workspaces, "Workspace Down".to_owned()),
        "left_workspace_key" => (ShortcutCategory::Workspaces, "Workspace Left".to_owned()),
        "right_workspace_key" => (ShortcutCategory::Workspaces, "Workspace Right".to_owned()),
        "move_window_next_workspace_key" => (
            ShortcutCategory::Workspaces,
            "Move Window to Next Workspace".to_owned(),
        ),
        "move_window_prev_workspace_key" => (
            ShortcutCategory::Workspaces,
            "Move Window to Previous Workspace".to_owned(),
        ),
        "show_desktop_key" => (ShortcutCategory::Navigation, "Show Desktop".to_owned()),
        "popup_menu_key" => (ShortcutCategory::Navigation, "Window Actions Menu".to_owned()),
        "cycle_windows_key" => (ShortcutCategory::Navigation, "Switch Windows".to_owned()),
        "cycle_reverse_windows_key" => (
            ShortcutCategory::Navigation,
            "Switch Windows (Reverse)".to_owned(),
        ),
        "switch_window_key" => (
            ShortcutCategory::Navigation,
            "Switch Same-Application Windows".to_owned(),
        ),
        "close_window_key" => (ShortcutCategory::Windows, "Close Window".to_owned()),
        "maximize_window_key" => (ShortcutCategory::Windows, "Maximize Window".to_owned()),
        "hide_window_key" => (ShortcutCategory::Windows, "Minimize Window".to_owned()),
        "fullscreen_key" => (ShortcutCategory::Windows, "Toggle Fullscreen".to_owned()),
        "stick_window_key" => (ShortcutCategory::Windows, "Always on Visible Workspace".to_owned()),
        "above_key" => (ShortcutCategory::Windows, "Always on Top".to_owned()),
        "move_window_key" => (ShortcutCategory::Windows, "Move Window".to_owned()),
        "resize_window_key" => (ShortcutCategory::Windows, "Resize Window".to_owned()),
        "raise_window_key" => (ShortcutCategory::Windows, "Raise Window".to_owned()),
        "lower_window_key" => (ShortcutCategory::Windows, "Lower Window".to_owned()),
        "tile_left_key" => (ShortcutCategory::Windows, "Tile Window Left".to_owned()),
        "tile_right_key" => (ShortcutCategory::Windows, "Tile Window Right".to_owned()),
        "tile_up_key" => (ShortcutCategory::Windows, "Tile Window Up".to_owned()),
        "tile_down_key" => (ShortcutCategory::Windows, "Tile Window Down".to_owned()),
        "tile_up_left_key" => (ShortcutCategory::Windows, "Tile Window Top-Left".to_owned()),
        "tile_up_right_key" => (ShortcutCategory::Windows, "Tile Window Top-Right".to_owned()),
        "tile_down_left_key" => (ShortcutCategory::Windows, "Tile Window Bottom-Left".to_owned()),
        "tile_down_right_key" => (ShortcutCategory::Windows, "Tile Window Bottom-Right".to_owned()),
        other => (
            ShortcutCategory::Windows,
            other.trim_end_matches("_key").replace('_', " "),
        ),
    }
}

/// Ensures unused imports do not warn when building tests/lib.
pub fn _keep_set_unused(_: HashSet<String>) {}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn formats_accelerators_for_display() {
        assert_eq!(
            format_accelerator_display("<Primary><Alt>t"),
            "Ctrl + Alt + T"
        );
        assert_eq!(format_accelerator_display("<Super>e"), "Super + E");
        assert_eq!(format_accelerator_display("<Alt>space"), "Alt + Space");
    }

    #[test]
    fn detects_shortcut_conflicts() {
        let list = vec![KeyboardShortcut {
            id: "/commands/custom/<Primary><Alt>t".into(),
            property_path: "/commands/custom/<Primary><Alt>t".into(),
            scope: ShortcutScope::Commands,
            category: ShortcutCategory::Applications,
            action_value: "exo-open --launch TerminalEmulator".into(),
            label: "Launch Terminal".into(),
            accelerator: "<Primary><Alt>t".into(),
            is_custom: true,
        }];
        assert!(find_conflict(&list, "<Control><Alt>t", "other").is_some());
        assert!(find_conflict(&list, "<Primary><Alt>t", &list[0].id).is_none());
        assert!(find_conflict(&list, "<Super>t", "other").is_none());
    }
}
