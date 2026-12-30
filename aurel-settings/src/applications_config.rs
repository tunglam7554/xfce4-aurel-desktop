//! Default applications discovery/assignment (GIO `AppInfo` + XFCE `helpers.rc`)
//! and removable media handling (`thunar-volman` Xfconf channel).

use gtk::gio;
use gtk::glib;
use gtk::prelude::*;
use std::collections::BTreeSet;
use std::ffi::{c_char, c_void, CString};
use std::path::PathBuf;
use std::rc::Rc;

const VOLMAN_CHANNEL: &str = "thunar-volman";

#[link(name = "xfconf-0")]
extern "C" {
    fn xfconf_init(error: *mut *mut glib::ffi::GError) -> glib::ffi::gboolean;
    fn xfconf_channel_get(name: *const c_char) -> *mut c_void;
    fn xfconf_channel_get_bool(channel: *mut c_void, property: *const c_char, default: i32) -> i32;
    fn xfconf_channel_set_bool(channel: *mut c_void, property: *const c_char, value: i32) -> i32;
}

/// Default application category.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AppCategory {
    WebBrowser,
    Mail,
    Calendar,
    Music,
    Video,
    Photos,
    Terminal,
    FileManager,
}

impl AppCategory {
    pub const ALL: &'static [Self] = &[
        Self::WebBrowser,
        Self::Mail,
        Self::Calendar,
        Self::Music,
        Self::Video,
        Self::Photos,
        Self::Terminal,
        Self::FileManager,
    ];

    pub fn title(self) -> &'static str {
        match self {
            Self::WebBrowser => "Web Browser",
            Self::Mail => "Mail",
            Self::Calendar => "Calendar",
            Self::Music => "Music",
            Self::Video => "Video",
            Self::Photos => "Photos",
            Self::Terminal => "Terminal",
            Self::FileManager => "File Manager",
        }
    }

    pub fn description(self) -> &'static str {
        match self {
            Self::WebBrowser => "Opens web links and HTML documents",
            Self::Mail => "Handles email links and messages",
            Self::Calendar => "Opens calendar files and events",
            Self::Music => "Plays audio files and music",
            Self::Video => "Plays video files and movies",
            Self::Photos => "Opens images and photos",
            Self::Terminal => "Preferred terminal emulator",
            Self::FileManager => "Opens folders and local files",
        }
    }

    pub fn fallback_icon(self) -> &'static str {
        match self {
            Self::WebBrowser => "web-browser-symbolic",
            Self::Mail => "mail-unread-symbolic",
            Self::Calendar => "x-office-calendar-symbolic",
            Self::Music => "audio-x-generic-symbolic",
            Self::Video => "video-x-generic-symbolic",
            Self::Photos => "image-x-generic-symbolic",
            Self::Terminal => "utilities-terminal-symbolic",
            Self::FileManager => "system-file-manager-symbolic",
        }
    }

    /// Primary MIME type / URI scheme used for default lookup & assignment.
    pub fn primary_mime(self) -> Option<&'static str> {
        match self {
            Self::WebBrowser => Some("x-scheme-handler/http"),
            Self::Mail => Some("x-scheme-handler/mailto"),
            Self::Calendar => Some("text/calendar"),
            Self::Music => Some("audio/mpeg"),
            Self::Video => Some("video/mp4"),
            Self::Photos => Some("image/jpeg"),
            Self::Terminal => None,
            Self::FileManager => Some("inode/directory"),
        }
    }

    /// All MIME types updated when setting this category's default application.
    pub fn associated_mimes(self) -> &'static [&'static str] {
        match self {
            Self::WebBrowser => &[
                "x-scheme-handler/http",
                "x-scheme-handler/https",
                "text/html",
                "application/xhtml+xml",
            ],
            Self::Mail => &["x-scheme-handler/mailto", "message/rfc822"],
            Self::Calendar => &["text/calendar", "application/ics"],
            Self::Music => &[
                "audio/mpeg",
                "audio/ogg",
                "audio/flac",
                "audio/x-wav",
                "audio/mp4",
                "audio/x-flac",
            ],
            Self::Video => &[
                "video/mp4",
                "video/x-matroska",
                "video/webm",
                "video/ogg",
                "video/x-msvideo",
            ],
            Self::Photos => &[
                "image/jpeg",
                "image/png",
                "image/webp",
                "image/gif",
                "image/svg+xml",
            ],
            Self::Terminal => &[],
            Self::FileManager => &["inode/directory"],
        }
    }

    /// XFCE `helpers.rc` key when the category maps to an XFCE preferred app.
    pub fn xfce_helper_key(self) -> Option<&'static str> {
        match self {
            Self::WebBrowser => Some("WebBrowser"),
            Self::Mail => Some("MailReader"),
            Self::Terminal => Some("TerminalEmulator"),
            Self::FileManager => Some("FileManager"),
            _ => None,
        }
    }
}

/// An installed desktop application candidate.
#[derive(Clone)]
pub struct AppEntry {
    pub id: String,
    pub name: String,
    pub description: String,
    pub icon: Option<gio::Icon>,
    pub info: gio::AppInfo,
}

/// Returns the currently configured default app for `category`, if any.
pub fn current_default(category: AppCategory) -> Option<AppEntry> {
    if category == AppCategory::Terminal {
        return current_terminal_default();
    }
    let mime = category.primary_mime()?;
    let info = gio::AppInfo::default_for_type(mime, false)?;
    Some(app_entry_from_info(info))
}

/// Lists installed applications compatible with `category`.
pub fn compatible_apps(category: AppCategory) -> Vec<AppEntry> {
    let mut seen = BTreeSet::new();
    let mut apps = Vec::new();

    if category == AppCategory::Terminal {
        for info in gio::AppInfo::all() {
            if !info.should_show() && !is_terminal_desktop(&info) {
                continue;
            }
            if !is_terminal_desktop(&info) {
                continue;
            }
            if let Some(id) = info.id() {
                let id_str = id.to_string();
                if seen.insert(id_str) {
                    apps.push(app_entry_from_info(info));
                }
            }
        }
    } else if let Some(mime) = category.primary_mime() {
        for info in gio::AppInfo::recommended_for_type(mime)
            .into_iter()
            .chain(gio::AppInfo::all_for_type(mime))
        {
            if let Some(id) = info.id() {
                let id_str = id.to_string();
                if seen.insert(id_str) {
                    apps.push(app_entry_from_info(info));
                }
            }
        }
    }

    apps.sort_by(|a, b| a.name.to_lowercase().cmp(&b.name.to_lowercase()));
    apps
}

/// Applies `entry` as the default application for `category`.
pub fn set_default(category: AppCategory, entry: &AppEntry) -> Result<(), String> {
    if category == AppCategory::Terminal {
        return set_terminal_helper(&entry.id);
    }

    for mime in category.associated_mimes() {
        entry
            .info
            .set_as_default_for_type(mime)
            .map_err(|e| format!("Failed to set default for {mime}: {e}"))?;
    }

    // Keep XFCE helpers.rc in sync for WebBrowser / MailReader / FileManager when possible.
    if let Some(helper_key) = category.xfce_helper_key() {
        let stem = entry.id.trim_end_matches(".desktop");
        if xfce_helper_exists(stem) {
            let _ = write_xfce_helper(helper_key, stem);
        }
    }
    Ok(())
}

fn app_entry_from_info(info: gio::AppInfo) -> AppEntry {
    let id = info.id().map(|s| s.to_string()).unwrap_or_default();
    let name = info.display_name().to_string();
    let description = info
        .description()
        .map(|s| s.to_string())
        .unwrap_or_default();
    let icon = info.icon();
    AppEntry {
        id,
        name,
        description,
        icon,
        info,
    }
}

fn is_terminal_desktop(info: &gio::AppInfo) -> bool {
    let Some(id) = info.id() else {
        return false;
    };
    let Some(desktop) = gio::DesktopAppInfo::new(id.as_str()) else {
        return false;
    };
    desktop
        .categories()
        .is_some_and(|cats| cats.split(';').any(|c| c == "TerminalEmulator"))
}

fn helpers_rc_path() -> Option<PathBuf> {
    let home = glib::home_dir();
    Some(home.join(".config/xfce4/helpers.rc"))
}

fn read_xfce_helper(key: &str) -> Option<String> {
    let path = helpers_rc_path()?;
    let content = std::fs::read_to_string(path).ok()?;
    for line in content.lines() {
        let trimmed = line.trim();
        if let Some((k, v)) = trimmed.split_once('=') {
            if k.trim() == key && !v.trim().is_empty() {
                return Some(v.trim().to_owned());
            }
        }
    }
    None
}

fn write_xfce_helper(key: &str, value: &str) -> Result<(), String> {
    let path = helpers_rc_path().ok_or_else(|| "Could not determine config path.".to_owned())?;
    if let Some(parent) = path.parent() {
        std::fs::create_dir_all(parent)
            .map_err(|e| format!("Failed to create XFCE config directory: {e}"))?;
    }
    let existing = std::fs::read_to_string(&path).unwrap_or_default();
    let mut lines = Vec::new();
    let mut replaced = false;
    for line in existing.lines() {
        if let Some((k, _)) = line.split_once('=') {
            if k.trim() == key {
                lines.push(format!("{key}={value}"));
                replaced = true;
                continue;
            }
        }
        lines.push(line.to_owned());
    }
    if !replaced {
        lines.push(format!("{key}={value}"));
    }
    let mut out = lines.join("\n");
    out.push('\n');
    std::fs::write(&path, out).map_err(|e| format!("Failed to save {key}: {e}"))
}

fn xfce_helper_exists(stem: &str) -> bool {
    PathBuf::from(format!("/usr/share/xfce4/helpers/{stem}.desktop")).is_file()
        || glib::home_dir()
            .join(format!(".local/share/xfce4/helpers/{stem}.desktop"))
            .is_file()
}

fn current_terminal_default() -> Option<AppEntry> {
    let candidates = compatible_apps(AppCategory::Terminal);
    if let Some(helper) = read_xfce_helper("TerminalEmulator") {
        let lower = helper.to_lowercase();
        if let Some(found) = candidates.iter().find(|a| {
            a.id.trim_end_matches(".desktop").to_lowercase() == lower
                || a.name.to_lowercase().contains(&lower)
        }) {
            return Some(found.clone());
        }
    }
    candidates.into_iter().next()
}

fn set_terminal_helper(desktop_id: &str) -> Result<(), String> {
    let stem = desktop_id.trim_end_matches(".desktop");
    write_xfce_helper("TerminalEmulator", stem)
}

/// Removable media automation settings backed by `thunar-volman`.
#[derive(Clone, Copy, Debug)]
pub struct RemovableMediaSettings {
    pub supported: bool,
    pub automount_media: bool,
    pub automount_drives: bool,
    pub autobrowse: bool,
    pub autoplay_audio_cds: bool,
    pub autoplay_video_dvds: bool,
    pub autoplay_ipods: bool,
    pub autophoto: bool,
}

impl Default for RemovableMediaSettings {
    fn default() -> Self {
        Self {
            supported: false,
            automount_media: false,
            automount_drives: false,
            autobrowse: false,
            autoplay_audio_cds: false,
            autoplay_video_dvds: false,
            autoplay_ipods: false,
            autophoto: false,
        }
    }
}

fn volman_channel() -> Option<*mut c_void> {
    unsafe {
        if xfconf_init(std::ptr::null_mut()) == 0 {
            return None;
        }
        let cname = CString::new(VOLMAN_CHANNEL).ok()?;
        let ch = xfconf_channel_get(cname.as_ptr());
        if ch.is_null() {
            None
        } else {
            Some(ch)
        }
    }
}

fn get_volman_bool(ch: *mut c_void, prop: &str) -> bool {
    let Ok(cprop) = CString::new(prop) else {
        return false;
    };
    unsafe { xfconf_channel_get_bool(ch, cprop.as_ptr(), 0) != 0 }
}

pub fn load_removable_media() -> RemovableMediaSettings {
    let Some(ch) = volman_channel() else {
        return RemovableMediaSettings::default();
    };
    RemovableMediaSettings {
        supported: true,
        automount_media: get_volman_bool(ch, "/automount-media/enabled"),
        automount_drives: get_volman_bool(ch, "/automount-drives/enabled"),
        autobrowse: get_volman_bool(ch, "/autobrowse/enabled"),
        autoplay_audio_cds: get_volman_bool(ch, "/autoplay-audio-cds/enabled"),
        autoplay_video_dvds: get_volman_bool(ch, "/autoplay-video-cds/enabled"),
        autoplay_ipods: get_volman_bool(ch, "/autoplay-ipods/enabled"),
        autophoto: get_volman_bool(ch, "/autophoto/enabled"),
    }
}

pub fn set_volman_bool(prop: &str, enabled: bool) -> Result<(), String> {
    let ch = volman_channel().ok_or_else(|| "Removable media service is unavailable.".to_owned())?;
    let cprop = CString::new(prop).map_err(|_| "Invalid property name.".to_owned())?;
    if unsafe { xfconf_channel_set_bool(ch, cprop.as_ptr(), i32::from(enabled)) != 0 } {
        Ok(())
    } else {
        Err("Failed to save removable media setting.".to_owned())
    }
}

pub fn watch_volman_changes(on_change: Rc<dyn Fn()>) -> Option<Box<dyn std::any::Any>> {
    let conn = gio::bus_get_sync(gio::BusType::Session, gio::Cancellable::NONE).ok()?;
    let sub_id = conn.signal_subscribe(
        Some("org.xfce.Xfconf"),
        Some("org.xfce.Xfconf"),
        Some("PropertyChanged"),
        Some("/org/xfce/Xfconf"),
        Some(VOLMAN_CHANNEL),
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
    fn all_categories_have_titles_and_icons() {
        for cat in AppCategory::ALL {
            assert!(!cat.title().is_empty());
            assert!(!cat.description().is_empty());
            assert!(!cat.fallback_icon().is_empty());
        }
    }

    #[test]
    fn browser_updates_http_https_and_html() {
        let mimes = AppCategory::WebBrowser.associated_mimes();
        assert!(mimes.contains(&"x-scheme-handler/http"));
        assert!(mimes.contains(&"x-scheme-handler/https"));
        assert!(mimes.contains(&"text/html"));
    }
}
