//! XFCE notification settings: the `xfce4-notifyd` Xfconf channel, and the
//! check that xfce4-notifyd is the service actually showing notifications.

use crate::pages::power_dbus::call;
use gtk::gio;
use gtk::glib::{self, translate::from_glib_none};
use gtk::prelude::*;
use std::ffi::{c_char, c_void, CString};

pub const DO_NOT_DISTURB: &str = "/do-not-disturb";
pub const HISTORY: &str = "/notification-log";
pub const POSITION: &str = "/notify-location";
pub const KNOWN: &str = "/applications/known_applications";
pub const MUTED: &str = "/applications/muted_applications";
pub const DENIED_URGENT: &str = "/applications/denied-critical-notifications";
pub const EXCLUDED_FROM_HISTORY: &str = "/applications/excluded-from-log";

#[link(name = "xfconf-0")]
extern "C" {
    fn xfconf_init(error: *mut *mut glib::ffi::GError) -> glib::ffi::gboolean;
    fn xfconf_channel_get(name: *const c_char) -> *mut c_void;
    fn xfconf_channel_is_property_locked(channel: *mut c_void, property: *const c_char) -> i32;
    fn xfconf_channel_get_bool(channel: *mut c_void, property: *const c_char, default: i32) -> i32;
    fn xfconf_channel_set_bool(channel: *mut c_void, property: *const c_char, value: i32) -> i32;
    fn xfconf_channel_get_uint(channel: *mut c_void, property: *const c_char, default: u32) -> u32;
    fn xfconf_channel_set_uint(channel: *mut c_void, property: *const c_char, value: u32) -> i32;
    fn xfconf_channel_get_string(
        channel: *mut c_void,
        property: *const c_char,
        default: *const c_char,
    ) -> *mut c_char;
    fn xfconf_channel_set_string(
        channel: *mut c_void,
        property: *const c_char,
        value: *const c_char,
    ) -> i32;
    fn xfconf_channel_get_string_list(
        channel: *mut c_void,
        property: *const c_char,
    ) -> *mut *mut c_char;
    fn xfconf_channel_set_string_list(
        channel: *mut c_void,
        property: *const c_char,
        values: *const *const c_char,
    ) -> i32;
    fn xfconf_channel_reset_property(channel: *mut c_void, property: *const c_char, recursive: i32);
}

/// What the running xfce4-notifyd supports, from its version.
#[derive(Clone, Copy)]
pub struct Features {
    pub urgent_control: bool,
    pub history_exclusion: bool,
    /// 0.9 stores the position as a name and added the two centre positions.
    named_position: bool,
}

impl Features {
    fn from_version(version: &str) -> Self {
        let mut parts = version.split('.').map(|part| part.parse::<u32>().unwrap_or(0));
        let mut next = || parts.next().unwrap_or(0);
        let version = (next(), next(), next());
        Self {
            urgent_control: version >= (0, 7, 0),
            history_exclusion: version >= (0, 7, 3),
            named_position: version >= (0, 9, 0),
        }
    }

    /// Position labels, in the order used by `position` and `set_position`.
    /// The first four match the numbers stored by versions before 0.9.
    pub fn positions(&self) -> &'static [(&'static str, &'static str)] {
        const ALL: &[(&str, &str)] = &[
            ("top-left", "Top left"),
            ("bottom-left", "Bottom left"),
            ("top-right", "Top right"),
            ("bottom-right", "Bottom right"),
            ("top-center", "Top center"),
            ("bottom-center", "Bottom center"),
        ];
        &ALL[..if self.named_position { 6 } else { 4 }]
    }
}

/// Asks the notification service who it is. This starts xfce4-notifyd if it is
/// installed and nothing else owns the name. Blocking: call from a worker.
pub fn detect() -> Result<Features, String> {
    let reply = call(
        gio::BusType::Session,
        "org.freedesktop.Notifications",
        "/org/freedesktop/Notifications",
        "org.freedesktop.Notifications",
        "GetServerInformation",
        None,
    )
    .map_err(|_| {
        "The notification service is not available. Check that xfce4-notifyd is installed."
            .to_owned()
    })?;
    let (name, _vendor, version, _spec) = reply
        .get::<(String, String, String, String)>()
        .ok_or("The notification service sent an unexpected reply.")?;
    if name != "Xfce Notify Daemon" {
        return Err(format!(
            "Notifications are handled by “{name}”. These settings only apply to the XFCE notification service (xfce4-notifyd)."
        ));
    }
    Ok(Features::from_version(&version))
}

#[derive(Clone, Copy)]
pub struct Config(*mut c_void);

fn cstring(value: &str) -> CString {
    // Property names are constants and values come from C strings.
    CString::new(value).unwrap_or_default()
}

fn saved(result: i32) -> Result<(), String> {
    (result != 0)
        .then_some(())
        .ok_or_else(|| "XFCE could not save this notification setting.".into())
}

impl Config {
    pub fn open() -> Result<Self, String> {
        let error = || "XFCE configuration service is unavailable.".to_owned();
        if unsafe { xfconf_init(std::ptr::null_mut()) } == 0 {
            return Err(error());
        }
        let channel = unsafe { xfconf_channel_get(cstring("xfce4-notifyd").as_ptr()) };
        (!channel.is_null()).then_some(Self(channel)).ok_or_else(error)
    }

    /// Calls `changed` whenever any notification setting changes, from any app.
    pub fn watch(&self, changed: impl Fn() + 'static) {
        let object: glib::Object =
            unsafe { from_glib_none(self.0 as *mut glib::gobject_ffi::GObject) };
        object.connect_local("property-changed", false, move |_| {
            changed();
            None
        });
    }

    /// False when an administrator has locked the property.
    pub fn writable(&self, property: &str) -> bool {
        unsafe { xfconf_channel_is_property_locked(self.0, cstring(property).as_ptr()) == 0 }
    }

    pub fn flag(&self, property: &str) -> bool {
        unsafe { xfconf_channel_get_bool(self.0, cstring(property).as_ptr(), 0) != 0 }
    }

    pub fn set_flag(&self, property: &str, value: bool) -> Result<(), String> {
        let property = cstring(property);
        saved(unsafe { xfconf_channel_set_bool(self.0, property.as_ptr(), value.into()) })
    }

    /// Index into `features.positions()`; the daemon's default is top right.
    pub fn position(&self, features: Features) -> usize {
        const TOP_RIGHT: usize = 2;
        let property = cstring(POSITION);
        if !features.named_position {
            let value = unsafe { xfconf_channel_get_uint(self.0, property.as_ptr(), 2) } as usize;
            return if value < 4 { value } else { TOP_RIGHT };
        }
        let value = unsafe {
            xfconf_channel_get_string(self.0, property.as_ptr(), cstring("top-right").as_ptr())
        };
        if value.is_null() {
            return TOP_RIGHT;
        }
        let value: glib::GString = unsafe { glib::translate::from_glib_full(value) };
        features
            .positions()
            .iter()
            .position(|(id, _)| *id == value.as_str())
            .unwrap_or(TOP_RIGHT)
    }

    pub fn set_position(&self, features: Features, index: usize) -> Result<(), String> {
        let Some((id, _)) = features.positions().get(index) else {
            return Ok(());
        };
        let property = cstring(POSITION);
        saved(unsafe {
            if features.named_position {
                xfconf_channel_set_string(self.0, property.as_ptr(), cstring(id).as_ptr())
            } else {
                xfconf_channel_set_uint(self.0, property.as_ptr(), index as u32)
            }
        })
    }

    pub fn list(&self, property: &str) -> Vec<String> {
        let values = unsafe { xfconf_channel_get_string_list(self.0, cstring(property).as_ptr()) };
        if values.is_null() {
            return Vec::new();
        }
        let values: Vec<glib::GString> =
            unsafe { glib::translate::FromGlibPtrContainer::from_glib_full(values) };
        values.into_iter().map(Into::into).collect()
    }

    /// Adds `app` to a list property or removes it, keeping the other entries.
    pub fn set_listed(&self, property: &str, app: &str, listed: bool) -> Result<(), String> {
        let mut values = self.list(property);
        values.retain(|value| value != app);
        if listed {
            values.push(app.to_owned());
        }
        let property = cstring(property);
        // Like xfce4-notifyd's own settings, drop a list once it is empty.
        if values.is_empty() {
            unsafe { xfconf_channel_reset_property(self.0, property.as_ptr(), 0) };
            return Ok(());
        }
        let owned: Vec<CString> = values.iter().map(|value| cstring(value)).collect();
        let mut pointers: Vec<*const c_char> = owned.iter().map(|value| value.as_ptr()).collect();
        pointers.push(std::ptr::null());
        saved(unsafe {
            xfconf_channel_set_string_list(self.0, property.as_ptr(), pointers.as_ptr())
        })
    }
}
