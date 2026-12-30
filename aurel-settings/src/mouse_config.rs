//! Pointing device discovery (`/proc/bus/input/devices`) and
//! XFCE `pointers` Xfconf channel configuration.

use gtk::gio;
use gtk::glib;
use std::ffi::{c_char, c_void, CString};
use std::process::Command;
use std::rc::Rc;

const POINTERS_CHANNEL: &str = "pointers";

#[link(name = "xfconf-0")]
extern "C" {
    fn xfconf_init(error: *mut *mut glib::ffi::GError) -> glib::ffi::gboolean;
    fn xfconf_channel_get(name: *const c_char) -> *mut c_void;
    fn xfconf_channel_get_bool(channel: *mut c_void, property: *const c_char, default: i32) -> i32;
    fn xfconf_channel_set_bool(channel: *mut c_void, property: *const c_char, value: i32) -> i32;
    fn xfconf_channel_get_double(
        channel: *mut c_void,
        property: *const c_char,
        default: f64,
    ) -> f64;
    fn xfconf_channel_set_double(
        channel: *mut c_void,
        property: *const c_char,
        value: f64,
    ) -> i32;
    fn xfconf_channel_get_int(channel: *mut c_void, property: *const c_char, default: i32) -> i32;
    fn xfconf_channel_set_int(channel: *mut c_void, property: *const c_char, value: i32) -> i32;
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DeviceKind {
    Mouse,
    Touchpad,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct PointingDevice {
    pub name: String,
    pub xfconf_name: String,
    pub kind: DeviceKind,
    pub connection: String,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PrimaryButton {
    Left,
    Right,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AccelProfile {
    Adaptive,
    Flat,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ClickMethod {
    ButtonAreas,
    ClickFinger,
}

#[derive(Clone, Debug)]
pub struct MouseSettings {
    pub primary_button: PrimaryButton,
    /// Pointer speed in libinput range `-1.0..=1.0`.
    pub speed: f64,
    pub natural_scrolling: bool,
    pub accel_profile: AccelProfile,
}

#[derive(Clone, Debug)]
pub struct TouchpadSettings {
    pub enabled: bool,
    /// Pointer speed in libinput range `-1.0..=1.0`.
    pub speed: f64,
    pub natural_scrolling: bool,
    pub tap_to_click: bool,
    pub two_finger_scroll: bool,
    pub edge_scroll: bool,
    pub click_method: ClickMethod,
    pub disable_while_typing: bool,
}

fn pointers_channel() -> Option<*mut c_void> {
    unsafe {
        if xfconf_init(std::ptr::null_mut()) == 0 {
            return None;
        }
        let cname = CString::new(POINTERS_CHANNEL).ok()?;
        let ch = xfconf_channel_get(cname.as_ptr());
        if ch.is_null() {
            None
        } else {
            Some(ch)
        }
    }
}

pub fn discover_devices() -> Vec<PointingDevice> {
    let Ok(content) = std::fs::read_to_string("/proc/bus/input/devices") else {
        return Vec::new();
    };
    let mut devices = parse_proc_input_devices(&content);
    let known = list_xfconf_device_names();
    if !known.is_empty() {
        for dev in &mut devices {
            if let Some(matched) = match_xfconf_name(&dev.name, &known) {
                dev.xfconf_name = matched;
            }
        }
    }
    // Prefer dedicated mice (e.g. USB/Bluetooth mouse) over combo keyboard+mouse receivers.
    devices.sort_by_key(|d| {
        let lower = d.name.to_lowercase();
        let is_combo = lower.contains("keyboard") && lower.contains("mouse");
        (d.kind != DeviceKind::Mouse, is_combo, d.name.clone())
    });
    devices
}

fn list_xfconf_device_names() -> Vec<String> {
    let Ok(out) = Command::new("xfconf-query")
        .args(["-c", POINTERS_CHANNEL, "-l"])
        .output()
    else {
        return Vec::new();
    };
    if !out.status.success() {
        return Vec::new();
    }
    let mut names = Vec::new();
    for line in String::from_utf8_lossy(&out.stdout).lines() {
        let trimmed = line.trim();
        if let Some(rest) = trimmed.strip_prefix('/') {
            if let Some(dev_name) = rest.split('/').next() {
                if !dev_name.is_empty() && !names.iter().any(|n| n == dev_name) {
                    names.push(dev_name.to_owned());
                }
            }
        }
    }
    names
}

fn match_xfconf_name(dev_name: &str, known: &[String]) -> Option<String> {
    // 1. Exact match with sanitize_xfconf_name(dev_name) first.
    let expected = sanitize_xfconf_name(dev_name);
    if let Some(found) = known.iter().find(|k| *k == &expected) {
        return Some(found.clone());
    }
    // 2. Fallback: exact normalized match.
    let normalize = |s: &str| {
        s.chars()
            .filter(|c| c.is_ascii_alphanumeric())
            .flat_map(|c| c.to_lowercase())
            .collect::<String>()
    };
    let target = normalize(dev_name);
    if target.is_empty() {
        return None;
    }
    if let Some(found) = known.iter().find(|k| normalize(k) == target) {
        return Some(found.clone());
    }
    known
        .iter()
        .find(|k| {
            let nk = normalize(k);
            !nk.is_empty() && (nk.contains(&target) || target.contains(&nk))
        })
        .cloned()
}

pub fn parse_proc_input_devices(content: &str) -> Vec<PointingDevice> {
    let mut devices = Vec::new();
    let mut bus = String::new();
    let mut name = String::new();
    let mut handlers = String::new();
    let mut has_abs = false;
    let mut has_rel = false;
    let mut has_mouse = false;

    let flush = |devices: &mut Vec<PointingDevice>,
                 bus: &str,
                 name: &str,
                 handlers: &str,
                 has_abs: bool,
                 has_rel: bool,
                 has_mouse: bool| {
        if name.is_empty() || !has_mouse {
            return;
        }
        let lower = name.to_lowercase();
        if lower.contains("virtual") || lower.contains("keyboard") && !lower.contains("mouse") {
            return;
        }
        let is_touchpad = lower.contains("touchpad")
            || lower.contains("trackpad")
            || lower.contains("synaptics")
            || lower.contains("elan")
            || (has_abs && !has_rel && handlers.contains("mouse"));
        let kind = if is_touchpad {
            DeviceKind::Touchpad
        } else {
            DeviceKind::Mouse
        };
        let connection = match bus {
            "0003" => "USB",
            "0005" => "Bluetooth",
            "0011" | "0018" => "Built-in",
            _ => "Connected",
        }
        .to_owned();
        let xfconf_name = sanitize_xfconf_name(name);
        devices.push(PointingDevice {
            name: name.to_owned(),
            xfconf_name,
            kind,
            connection,
        });
    };

    for line in content.lines() {
        let line = line.trim();
        if line.is_empty() {
            flush(&mut devices, &bus, &name, &handlers, has_abs, has_rel, has_mouse);
            bus.clear();
            name.clear();
            handlers.clear();
            has_abs = false;
            has_rel = false;
            has_mouse = false;
            continue;
        }
        if let Some(rest) = line.strip_prefix("I:") {
            if let Some(b) = rest.split_whitespace().find_map(|p| p.strip_prefix("Bus=")) {
                bus = b.to_owned();
            }
        } else if let Some(rest) = line.strip_prefix("N: Name=") {
            name = rest.trim_matches('"').to_owned();
        } else if let Some(rest) = line.strip_prefix("H: Handlers=") {
            handlers = rest.to_owned();
            if rest.split_whitespace().any(|h| h.starts_with("mouse")) {
                has_mouse = true;
            }
        } else if let Some(rest) = line.strip_prefix("B: EV=") {
            if let Ok(mask) = u64::from_str_radix(rest.trim(), 16) {
                has_rel = (mask & (1 << 2)) != 0;
                has_abs = (mask & (1 << 3)) != 0;
            }
        }
    }
    flush(&mut devices, &bus, &name, &handlers, has_abs, has_rel, has_mouse);
    devices
}

pub fn sanitize_xfconf_name(name: &str) -> String {
    name.chars()
        .filter(|c| *c != '/' && *c != '.')
        .map(|c| {
            if c.is_ascii_alphanumeric() || c == '-' || c == '_' {
                c
            } else {
                '_'
            }
        })
        .collect()
}

fn get_bool(ch: *mut c_void, prop: &str, default: bool) -> bool {
    let Ok(cprop) = CString::new(prop) else {
        return default;
    };
    unsafe { xfconf_channel_get_bool(ch, cprop.as_ptr(), i32::from(default)) != 0 }
}

fn set_bool(prop: &str, val: bool) -> Result<(), String> {
    let ch = pointers_channel().ok_or_else(|| "Xfconf pointers service is unavailable.".to_owned())?;
    let cprop = CString::new(prop).map_err(|_| "Invalid property name.".to_owned())?;
    if unsafe { xfconf_channel_set_bool(ch, cprop.as_ptr(), i32::from(val)) != 0 } {
        Ok(())
    } else {
        Err("Failed to save setting in Xfconf.".to_owned())
    }
}

fn get_double(ch: *mut c_void, prop: &str, default: f64) -> f64 {
    let Ok(cprop) = CString::new(prop) else {
        return default;
    };
    unsafe { xfconf_channel_get_double(ch, cprop.as_ptr(), default) }
}

fn set_double(prop: &str, val: f64) -> Result<(), String> {
    let ch = pointers_channel().ok_or_else(|| "Xfconf pointers service is unavailable.".to_owned())?;
    let cprop = CString::new(prop).map_err(|_| "Invalid property name.".to_owned())?;
    if unsafe { xfconf_channel_set_double(ch, cprop.as_ptr(), val) != 0 } {
        Ok(())
    } else {
        Err("Failed to save setting in Xfconf.".to_owned())
    }
}

fn get_int(ch: *mut c_void, prop: &str, default: i32) -> i32 {
    let Ok(cprop) = CString::new(prop) else {
        return default;
    };
    unsafe { xfconf_channel_get_int(ch, cprop.as_ptr(), default) }
}

fn set_int(prop: &str, val: i32) -> Result<(), String> {
    let ch = pointers_channel().ok_or_else(|| "Xfconf pointers service is unavailable.".to_owned())?;
    let cprop = CString::new(prop).map_err(|_| "Invalid property name.".to_owned())?;
    if unsafe { xfconf_channel_set_int(ch, cprop.as_ptr(), val) != 0 } {
        Ok(())
    } else {
        Err("Failed to save setting in Xfconf.".to_owned())
    }
}

fn get_int_array(prop: &str) -> Option<Vec<i32>> {
    let out = Command::new("xfconf-query")
        .args(["-c", POINTERS_CHANNEL, "-p", prop])
        .output()
        .ok()?;
    if !out.status.success() {
        return None;
    }
    let text = String::from_utf8_lossy(&out.stdout);
    let vals: Vec<i32> = text
        .lines()
        .filter_map(|l| l.trim().parse::<i32>().ok())
        .collect();
    (!vals.is_empty()).then_some(vals)
}

fn set_int_array(prop: &str, values: &[i32]) -> Result<(), String> {
    let mut cmd = Command::new("xfconf-query");
    cmd.args(["-c", POINTERS_CHANNEL, "-p", prop, "-n"]);
    for v in values {
        cmd.args(["-t", "int", "-s", &v.to_string()]);
    }
    let status = cmd
        .status()
        .map_err(|e| format!("Failed to update {prop}: {e}"))?;
    if status.success() {
        Ok(())
    } else {
        Err(format!("Failed to save property {prop} in Xfconf."))
    }
}

pub fn load_mouse_settings(dev: &PointingDevice) -> MouseSettings {
    let base = format!("/{}", dev.xfconf_name);
    let mut settings = MouseSettings {
        primary_button: PrimaryButton::Left,
        speed: 0.0,
        natural_scrolling: false,
        accel_profile: AccelProfile::Adaptive,
    };
    if let Some(ch) = pointers_channel() {
        let right_handed = get_bool(ch, &format!("{base}/RightHanded"), true);
        settings.primary_button = if right_handed {
            PrimaryButton::Left
        } else {
            PrimaryButton::Right
        };
        settings.speed = get_double(ch, &format!("{base}/Properties/libinput_Accel_Speed"), 0.0)
            .clamp(-1.0, 1.0);
        settings.natural_scrolling = get_bool(ch, &format!("{base}/ReverseScrolling"), false);
    }
    if let Some(profile) = get_int_array(&format!("{base}/Properties/libinput_Accel_Profile_Enabled"))
    {
        if profile.get(1) == Some(&1) {
            settings.accel_profile = AccelProfile::Flat;
        }
    }
    settings
}

pub fn set_primary_button(dev: &PointingDevice, button: PrimaryButton) -> Result<(), String> {
    set_bool(
        &format!("/{}/RightHanded", dev.xfconf_name),
        button == PrimaryButton::Left,
    )
}

pub fn set_pointer_speed(dev: &PointingDevice, speed: f64) -> Result<(), String> {
    let clamped = speed.clamp(-1.0, 1.0);
    let _ = set_double(
        &format!("/{}/Acceleration", dev.xfconf_name),
        (clamped + 1.0) * 5.0,
    );
    set_double(
        &format!("/{}/Properties/libinput_Accel_Speed", dev.xfconf_name),
        clamped,
    )
}

pub fn set_natural_scrolling(dev: &PointingDevice, enabled: bool) -> Result<(), String> {
    set_bool(&format!("/{}/ReverseScrolling", dev.xfconf_name), enabled)
}

pub fn set_accel_profile(dev: &PointingDevice, profile: AccelProfile) -> Result<(), String> {
    let vals = match profile {
        AccelProfile::Adaptive => [1, 0],
        AccelProfile::Flat => [0, 1],
    };
    set_int_array(
        &format!("/{}/Properties/libinput_Accel_Profile_Enabled", dev.xfconf_name),
        &vals,
    )
}

pub fn load_touchpad_settings(dev: &PointingDevice) -> TouchpadSettings {
    let base = format!("/{}", dev.xfconf_name);
    let mut settings = TouchpadSettings {
        enabled: true,
        speed: 0.0,
        natural_scrolling: false,
        tap_to_click: true,
        two_finger_scroll: true,
        edge_scroll: false,
        click_method: ClickMethod::ButtonAreas,
        disable_while_typing: true,
    };
    if let Some(ch) = pointers_channel() {
        settings.enabled = get_int(ch, &format!("{base}/Properties/Device_Enabled"), 1) != 0;
        settings.speed = get_double(ch, &format!("{base}/Properties/libinput_Accel_Speed"), 0.0)
            .clamp(-1.0, 1.0);
        settings.natural_scrolling = get_bool(ch, &format!("{base}/ReverseScrolling"), false);
        settings.tap_to_click =
            get_int(ch, &format!("{base}/Properties/libinput_Tapping_Enabled"), 1) != 0;
        settings.disable_while_typing = get_int(
            ch,
            &format!("{base}/Properties/libinput_Disable_While_Typing_Enabled"),
            1,
        ) != 0;
    }
    if let Some(scroll) = get_int_array(&format!("{base}/Properties/libinput_Scroll_Method_Enabled"))
    {
        settings.two_finger_scroll = scroll.first() == Some(&1);
        settings.edge_scroll = scroll.get(1) == Some(&1);
    }
    if let Some(click) = get_int_array(&format!("{base}/Properties/libinput_Click_Method_Enabled"))
    {
        if click.get(1) == Some(&1) {
            settings.click_method = ClickMethod::ClickFinger;
        }
    }
    settings
}

pub fn set_touchpad_enabled(dev: &PointingDevice, enabled: bool) -> Result<(), String> {
    set_int(
        &format!("/{}/Properties/Device_Enabled", dev.xfconf_name),
        i32::from(enabled),
    )
}

pub fn set_tap_to_click(dev: &PointingDevice, enabled: bool) -> Result<(), String> {
    set_int(
        &format!("/{}/Properties/libinput_Tapping_Enabled", dev.xfconf_name),
        i32::from(enabled),
    )
}

pub fn set_disable_while_typing(dev: &PointingDevice, enabled: bool) -> Result<(), String> {
    set_int(
        &format!(
            "/{}/Properties/libinput_Disable_While_Typing_Enabled",
            dev.xfconf_name
        ),
        i32::from(enabled),
    )
}

pub fn set_scroll_method(
    dev: &PointingDevice,
    two_finger: bool,
    edge: bool,
) -> Result<(), String> {
    set_int_array(
        &format!("/{}/Properties/libinput_Scroll_Method_Enabled", dev.xfconf_name),
        &[i32::from(two_finger), i32::from(edge), 0],
    )
}

pub fn set_click_method(dev: &PointingDevice, method: ClickMethod) -> Result<(), String> {
    let vals = match method {
        ClickMethod::ButtonAreas => [1, 0],
        ClickMethod::ClickFinger => [0, 1],
    };
    set_int_array(
        &format!("/{}/Properties/libinput_Click_Method_Enabled", dev.xfconf_name),
        &vals,
    )
}

pub fn watch_changes(on_change: Rc<dyn Fn()>) -> Option<Box<dyn std::any::Any>> {
    let conn = gio::bus_get_sync(gio::BusType::Session, gio::Cancellable::NONE).ok()?;
    let sub_id = conn.signal_subscribe(
        Some("org.xfce.Xfconf"),
        Some("org.xfce.Xfconf"),
        Some("PropertyChanged"),
        Some("/org/xfce/Xfconf"),
        Some(POINTERS_CHANNEL),
        gio::DBusSignalFlags::NONE,
        move |_, _, _, _, _, _| {
            on_change();
        },
    );
    Some(Box::new((conn, sub_id)))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_mouse_and_touchpad_from_proc() {
        let sample = "\
I: Bus=0003 Vendor=046d Product=c077 Version=0111
N: Name=\"Logitech USB Optical Mouse\"
H: Handlers=mouse0 event4
B: EV=17

I: Bus=0018 Vendor=04f3 Product=3128 Version=0100
N: Name=\"ELAN071A:00 04F3:3128 Touchpad\"
H: Handlers=mouse1 event7
B: EV=1b
";
        let devs = parse_proc_input_devices(sample);
        assert_eq!(devs.len(), 2);
        assert_eq!(devs[0].kind, DeviceKind::Mouse);
        assert_eq!(devs[0].connection, "USB");
        assert_eq!(devs[1].kind, DeviceKind::Touchpad);
        assert_eq!(devs[1].connection, "Built-in");
    }

    #[test]
    fn sanitizes_xfconf_names() {
        assert_eq!(
            sanitize_xfconf_name("Logitech USB Optical Mouse"),
            "Logitech_USB_Optical_Mouse"
        );
    }
}
