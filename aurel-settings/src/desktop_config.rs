//! XFCE desktop wallpaper and icon settings backed by the xfce4-desktop channel.

use gtk::glib::translate::ToGlibPtr;
use gtk::prelude::MonitorExt;
use std::ffi::{c_char, c_int, CStr, CString};
use std::path::PathBuf;
use std::sync::OnceLock;

#[derive(Clone, Debug)]
pub struct Monitor {
    pub id: String,
    pub label: String,
}

#[link(name = "xfconf-0")]
extern "C" {
    fn xfconf_init(error: *mut *mut gtk::glib::ffi::GError) -> gtk::glib::ffi::gboolean;
    fn xfconf_channel_get(name: *const c_char) -> *mut std::ffi::c_void;
    fn xfconf_channel_get_string(
        channel: *mut std::ffi::c_void,
        property: *const c_char,
        default_value: *const c_char,
    ) -> *mut c_char;
    fn xfconf_channel_get_int(
        channel: *mut std::ffi::c_void,
        property: *const c_char,
        default_value: c_int,
    ) -> c_int;
    fn xfconf_channel_get_uint(
        channel: *mut std::ffi::c_void,
        property: *const c_char,
        default_value: u32,
    ) -> u32;
    fn xfconf_channel_get_bool(
        channel: *mut std::ffi::c_void,
        property: *const c_char,
        default_value: gtk::glib::ffi::gboolean,
    ) -> gtk::glib::ffi::gboolean;
    fn xfconf_channel_set_string(
        channel: *mut std::ffi::c_void,
        property: *const c_char,
        value: *const c_char,
    ) -> gtk::glib::ffi::gboolean;
    fn xfconf_channel_set_int(
        channel: *mut std::ffi::c_void,
        property: *const c_char,
        value: c_int,
    ) -> gtk::glib::ffi::gboolean;
    fn xfconf_channel_set_uint(
        channel: *mut std::ffi::c_void,
        property: *const c_char,
        value: u32,
    ) -> gtk::glib::ffi::gboolean;
    fn xfconf_channel_set_bool(
        channel: *mut std::ffi::c_void,
        property: *const c_char,
        value: gtk::glib::ffi::gboolean,
    ) -> gtk::glib::ffi::gboolean;
}

#[link(name = "glib-2.0")]
extern "C" {
    fn g_free(memory: *mut std::ffi::c_void);
}

#[link(name = "gdk-3")]
extern "C" {
    fn gdk_screen_get_n_monitors(screen: *mut gtk::gdk::ffi::GdkScreen) -> c_int;
    fn gdk_screen_get_number(screen: *mut gtk::gdk::ffi::GdkScreen) -> c_int;
}

#[link(name = "wnck-3")]
extern "C" {
    fn wnck_screen_get_default() -> *mut std::ffi::c_void;
    fn wnck_screen_force_update(screen: *mut std::ffi::c_void);
    fn wnck_screen_get_active_workspace(screen: *mut std::ffi::c_void) -> *mut std::ffi::c_void;
    fn wnck_workspace_get_number(workspace: *mut std::ffi::c_void) -> c_int;
}

static XFCONF_READY: OnceLock<Result<(), String>> = OnceLock::new();

fn channel() -> Result<*mut std::ffi::c_void, String> {
    XFCONF_READY
        .get_or_init(|| {
            if unsafe { xfconf_init(std::ptr::null_mut()) } != 0 {
                Ok(())
            } else {
                Err("XFCE configuration service is unavailable.".into())
            }
        })
        .as_ref()
        .map_err(Clone::clone)?;
    let name = cstring("xfce4-desktop")?;
    let channel = unsafe { xfconf_channel_get(name.as_ptr()) };
    if channel.is_null() {
        Err("Could not open the XFCE desktop settings channel.".into())
    } else {
        Ok(channel)
    }
}

fn cstring(value: &str) -> Result<CString, String> {
    CString::new(value).map_err(|_| "The XFCE setting contains an invalid value.".into())
}

pub fn monitors() -> Vec<Monitor> {
    let Some(screen) = gtk::gdk::Screen::default() else {
        return Vec::new();
    };
    let screen_ptr = screen.to_glib_none().0;
    let count = unsafe { gdk_screen_get_n_monitors(screen_ptr) };
    let display = screen.display();
    (0..count)
        .filter_map(|index| {
            let monitor = display.monitor(index)?;
            // xfdesktop 4.20 uses GdkMonitor's model string in backdrop paths,
            // not the connector name (plug name).
            let model = monitor
                .model()
                .map(|model| model.to_string().replace([' ', '\t'], ""))
                .filter(|model| !model.is_empty());
            let path_segment = model
                .as_deref()
                .map(|model| format!("monitor{model}"))
                .unwrap_or_else(|| format!("monitor{index}"));
            let label = model.unwrap_or_else(|| format!("Monitor {}", index + 1));
            Some(Monitor {
                id: path_segment,
                label,
            })
        })
        .collect()
}

pub fn check() -> Result<(), String> {
    channel().map(|_| ())
}

fn screen_number() -> i32 {
    gtk::gdk::Screen::default()
        .map(|screen| unsafe { gdk_screen_get_number(screen.to_glib_none().0) })
        .unwrap_or(0)
}

pub fn active_workspace() -> i32 {
    let current = unsafe {
        let screen = wnck_screen_get_default();
        if screen.is_null() {
            0
        } else {
            wnck_screen_force_update(screen);
            let workspace = wnck_screen_get_active_workspace(screen);
            if workspace.is_null() {
                0
            } else {
                wnck_workspace_get_number(workspace).max(0)
            }
        }
    };

    let Ok(channel) = channel() else {
        return current;
    };
    let single_workspace = cstring("/backdrop/single-workspace-mode");
    let workspace_number = cstring("/backdrop/single-workspace-number");
    match (single_workspace, workspace_number) {
        (Ok(single_workspace), Ok(workspace_number)) => unsafe {
            if xfconf_channel_get_bool(channel, single_workspace.as_ptr(), 1) != 0 {
                xfconf_channel_get_int(channel, workspace_number.as_ptr(), 0).max(0)
            } else {
                current
            }
        },
        _ => current,
    }
}

fn backdrop_property(monitor: &str, workspace: i32, property: &str) -> String {
    format!("/backdrop/screen{}/{}/workspace{workspace}/{property}", screen_number(), monitor)
}

pub fn wallpaper(monitor: &str, workspace: i32) -> Result<Option<PathBuf>, String> {
    let channel = channel()?;
    for property_name in ["last-image", "image-path"] {
        let property = cstring(&backdrop_property(monitor, workspace, property_name))?;
        let empty = cstring("")?;
        let value = unsafe { xfconf_channel_get_string(channel, property.as_ptr(), empty.as_ptr()) };
        if value.is_null() {
            continue;
        }
        let path = unsafe { CStr::from_ptr(value) }.to_string_lossy().into_owned();
        unsafe { g_free(value.cast()) };
        if !path.is_empty() {
            return Ok(Some(PathBuf::from(path)));
        }
    }
    Ok(None)
}

pub fn image_style(monitor: &str, workspace: i32) -> Result<i32, String> {
    let channel = channel()?;
    let property = cstring(&backdrop_property(monitor, workspace, "image-style"))?;
    Ok(unsafe { xfconf_channel_get_int(channel, property.as_ptr(), 5) })
}

pub fn set_wallpaper(monitor: &str, workspace: i32, path: &str) -> Result<(), String> {
    let channel = channel()?;
    let property = cstring(&backdrop_property(monitor, workspace, "last-image"))?;
    let path = cstring(path)?;
    if unsafe { xfconf_channel_set_string(channel, property.as_ptr(), path.as_ptr()) } != 0 {
        Ok(())
    } else {
        Err("XFCE could not save the wallpaper selection.".into())
    }
}

pub fn set_image_style(monitor: &str, workspace: i32, style: i32) -> Result<(), String> {
    let channel = channel()?;
    let property = cstring(&backdrop_property(monitor, workspace, "image-style"))?;
    if unsafe { xfconf_channel_set_int(channel, property.as_ptr(), style) } != 0 {
        Ok(())
    } else {
        Err("XFCE could not save the wallpaper display mode.".into())
    }
}

fn get_int(property_name: &str, default_value: i32) -> Result<i32, String> {
    let channel = channel()?;
    let property = cstring(property_name)?;
    Ok(unsafe { xfconf_channel_get_int(channel, property.as_ptr(), default_value) })
}

fn set_int(property_name: &str, value: i32) -> Result<(), String> {
    let channel = channel()?;
    let property = cstring(property_name)?;
    if unsafe { xfconf_channel_set_int(channel, property.as_ptr(), value) } != 0 {
        Ok(())
    } else {
        Err("XFCE could not save this desktop icon setting.".into())
    }
}

fn get_uint(property_name: &str, default_value: u32) -> Result<u32, String> {
    let channel = channel()?;
    let property = cstring(property_name)?;
    Ok(unsafe { xfconf_channel_get_uint(channel, property.as_ptr(), default_value) })
}

fn set_uint(property_name: &str, value: u32) -> Result<(), String> {
    let channel = channel()?;
    let property = cstring(property_name)?;
    if unsafe { xfconf_channel_set_uint(channel, property.as_ptr(), value) } != 0 {
        Ok(())
    } else {
        Err("XFCE could not save this desktop icon setting.".into())
    }
}

fn get_bool(property_name: &str, default_value: bool) -> Result<bool, String> {
    let channel = channel()?;
    let property = cstring(property_name)?;
    Ok(unsafe {
        xfconf_channel_get_bool(channel, property.as_ptr(), default_value.into()) != 0
    })
}

fn set_bool(property_name: &str, value: bool) -> Result<(), String> {
    let channel = channel()?;
    let property = cstring(property_name)?;
    if unsafe { xfconf_channel_set_bool(channel, property.as_ptr(), value.into()) } != 0 {
        Ok(())
    } else {
        Err("XFCE could not save this desktop icon setting.".into())
    }
}

const ICON_STYLE: &str = "/desktop-icons/style";
const ICON_SIZE: &str = "/desktop-icons/icon-size";
const LABEL_SIZE: &str = "/desktop-icons/font-size";
const CUSTOM_LABEL_SIZE: &str = "/desktop-icons/use-custom-font-size";
const ICON_GRAVITY: &str = "/desktop-icons/gravity";

pub fn icon_style() -> Result<i32, String> {
    get_int(ICON_STYLE, 2)
}

pub fn set_icon_style(style: i32) -> Result<(), String> {
    set_int(ICON_STYLE, style.clamp(0, 2))
}

pub fn special_icon(key: &str) -> Result<bool, String> {
    get_bool(&format!("/desktop-icons/file-icons/{key}"), true)
}

pub fn set_special_icon(key: &str, visible: bool) -> Result<(), String> {
    set_bool(&format!("/desktop-icons/file-icons/{key}"), visible)
}

pub fn icon_size() -> Result<i32, String> {
    Ok(get_uint(ICON_SIZE, 48)? as i32)
}

pub fn set_icon_size(size: i32) -> Result<(), String> {
    set_uint(ICON_SIZE, size.clamp(16, 192) as u32)
}

pub fn label_size() -> Result<i32, String> {
    get_int(LABEL_SIZE, 12)
}

pub fn set_label_size(size: i32) -> Result<(), String> {
    set_bool(CUSTOM_LABEL_SIZE, true)?;
    set_int(LABEL_SIZE, size.clamp(2, 144))
}

pub fn custom_label_size() -> Result<bool, String> {
    get_bool(CUSTOM_LABEL_SIZE, false)
}

pub fn set_custom_label_size(enabled: bool) -> Result<(), String> {
    set_bool(CUSTOM_LABEL_SIZE, enabled)
}

pub fn icon_gravity() -> Result<i32, String> {
    get_int(ICON_GRAVITY, 0)
}

pub fn set_icon_gravity(gravity: i32) -> Result<(), String> {
    set_int(ICON_GRAVITY, gravity.clamp(0, 7))
}
