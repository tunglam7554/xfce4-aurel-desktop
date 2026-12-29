//! System sound preferences (Xfconf `xsettings` + GSettings sync),
//! dynamic XDG sound theme discovery, external change watching, and theme preview.

use gtk::gio;
use gtk::glib;
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::collections::BTreeSet;
use std::ffi::{c_char, c_void, CStr, CString};
use std::path::{Path, PathBuf};
use std::process::{Child, Command, Stdio};
use std::rc::Rc;

const XSETTINGS_CHANNEL: &str = "xsettings";
const PROP_ENABLE_EVENT_SOUNDS: &str = "/Net/EnableEventSounds";
const PROP_SOUND_THEME: &str = "/Net/SoundThemeName";
const GNOME_SOUND_SCHEMA: &str = "org.gnome.desktop.sound";

#[link(name = "xfconf-0")]
extern "C" {
    fn xfconf_init(error: *mut *mut glib::ffi::GError) -> glib::ffi::gboolean;
    fn xfconf_channel_get(name: *const c_char) -> *mut c_void;
    fn xfconf_channel_get_bool(channel: *mut c_void, property: *const c_char, default: i32) -> i32;
    fn xfconf_channel_set_bool(channel: *mut c_void, property: *const c_char, value: i32) -> i32;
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
}

/// An installed XDG sound theme.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SoundTheme {
    pub id: String,
    pub name: String,
    pub description: String,
    pub preview_file: Option<PathBuf>,
}

/// System sound preferences state.
#[derive(Clone, Debug)]
pub struct SystemSoundConfig {
    pub event_sounds_supported: bool,
    pub event_sounds_enabled: bool,
    pub active_theme: String,
    pub themes: Vec<SoundTheme>,
}

fn xfconf_channel() -> Option<*mut c_void> {
    // SAFETY: xfconf_init is idempotent; null error pointer is accepted.
    unsafe {
        if xfconf_init(std::ptr::null_mut()) == 0 {
            return None;
        }
        let name = CString::new(XSETTINGS_CHANNEL).ok()?;
        let ch = xfconf_channel_get(name.as_ptr());
        if ch.is_null() {
            None
        } else {
            Some(ch)
        }
    }
}

fn gsettings_sound() -> Option<gio::Settings> {
    let source = gio::SettingsSchemaSource::default()?;
    source.lookup(GNOME_SOUND_SCHEMA, true)?;
    Some(gio::Settings::new(GNOME_SOUND_SCHEMA))
}

/// Reads current system sound preferences and discovers installed sound themes.
pub fn load_config() -> SystemSoundConfig {
    let themes = discover_sound_themes();
    let mut event_sounds_supported = false;
    let mut event_sounds_enabled = false;
    let mut active_theme = String::from("default");

    if let Some(ch) = xfconf_channel() {
        event_sounds_supported = true;
        if let Ok(prop) = CString::new(PROP_ENABLE_EVENT_SOUNDS) {
            // SAFETY: valid xfconf channel and NUL-terminated property string.
            event_sounds_enabled = unsafe { xfconf_channel_get_bool(ch, prop.as_ptr(), 0) != 0 };
        }
        if let (Ok(prop), Ok(def)) = (CString::new(PROP_SOUND_THEME), CString::new("default")) {
            // SAFETY: valid xfconf channel and NUL-terminated strings; returned string is g_free'd.
            unsafe {
                let raw = xfconf_channel_get_string(ch, prop.as_ptr(), def.as_ptr());
                if !raw.is_null() {
                    active_theme = CStr::from_ptr(raw).to_string_lossy().into_owned();
                    glib::ffi::g_free(raw as *mut c_void);
                }
            }
        }
    } else if let Some(gs) = gsettings_sound() {
        event_sounds_supported = true;
        event_sounds_enabled = gs.boolean("event-sounds");
        active_theme = gs.string("theme-name").to_string();
    }

    // Fall back to default/first installed theme if the configured theme was removed.
    if !themes.is_empty() && !themes.iter().any(|t| t.id == active_theme) {
        active_theme = themes[0].id.clone();
    }

    SystemSoundConfig {
        event_sounds_supported,
        event_sounds_enabled,
        active_theme,
        themes,
    }
}

pub fn set_event_sounds_enabled(enabled: bool) -> Result<(), String> {
    let mut wrote = false;
    if let Some(ch) = xfconf_channel() {
        let prop = CString::new(PROP_ENABLE_EVENT_SOUNDS)
            .map_err(|_| "Invalid property name.".to_owned())?;
        let ok = unsafe { xfconf_channel_set_bool(ch, prop.as_ptr(), i32::from(enabled)) != 0 };
        if !ok {
            return Err("Failed to save System Sound Effects setting in Xfconf.".to_owned());
        }
        wrote = true;
    }
    if let Some(gs) = gsettings_sound() {
        if gs.set_boolean("event-sounds", enabled).is_ok() {
            wrote = true;
        }
    }
    if wrote {
        Ok(())
    } else {
        Err("Sound event configuration service is unavailable.".to_owned())
    }
}

pub fn set_sound_theme(theme_id: &str) -> Result<(), String> {
    let themes = discover_sound_themes();
    if !themes.iter().any(|t| t.id == theme_id) {
        return Err(format!("Sound theme '{theme_id}' is not installed."));
    }

    let mut wrote = false;
    if let Some(ch) = xfconf_channel() {
        let prop = CString::new(PROP_SOUND_THEME).map_err(|_| "Invalid property.".to_owned())?;
        let val = CString::new(theme_id).map_err(|_| "Invalid theme name.".to_owned())?;
        let ok = unsafe { xfconf_channel_set_string(ch, prop.as_ptr(), val.as_ptr()) != 0 };
        if !ok {
            return Err("Failed to save Sound Theme in Xfconf.".to_owned());
        }
        wrote = true;
    }
    if let Some(gs) = gsettings_sound() {
        let mapped = if theme_id == "default" {
            "freedesktop"
        } else {
            theme_id
        };
        if gs.set_string("theme-name", mapped).is_ok() {
            wrote = true;
        }
    }
    if wrote {
        Ok(())
    } else {
        Err("Sound theme configuration service is unavailable.".to_owned())
    }
}

/// Watches Xfconf and GSettings for external sound configuration changes.
/// Keeps returned subscriptions alive for the lifetime of the page.
pub fn watch_external_changes(on_change: Rc<dyn Fn()>) -> Vec<Box<dyn std::any::Any>> {
    let mut guards: Vec<Box<dyn std::any::Any>> = Vec::new();

    if let Ok(conn) = gio::bus_get_sync(gio::BusType::Session, gio::Cancellable::NONE) {
        let cb = on_change.clone();
        let sub_id = conn.signal_subscribe(
            Some("org.xfce.Xfconf"),
            Some("org.xfce.Xfconf"),
            Some("PropertyChanged"),
            Some("/org/xfce/Xfconf"),
            Some(XSETTINGS_CHANNEL),
            gio::DBusSignalFlags::NONE,
            move |_, _, _, _, _, params| {
                if let Some((_ch, prop, _val)) = params.get::<(String, String, glib::Variant)>() {
                    if prop == PROP_ENABLE_EVENT_SOUNDS || prop == PROP_SOUND_THEME {
                        cb();
                    }
                }
            },
        );
        guards.push(Box::new((conn, sub_id)));
    }

    if let Some(gs) = gsettings_sound() {
        let cb = on_change;
        let handler_id = gs.connect_changed(None, move |_, key| {
            if key == "event-sounds" || key == "theme-name" {
                cb();
            }
        });
        guards.push(Box::new((gs, handler_id)));
    }

    guards
}

fn sound_search_dirs() -> Vec<PathBuf> {
    let mut dirs = Vec::new();
    let mut seen = BTreeSet::new();
    let mut push_dir = |p: PathBuf| {
        if seen.insert(p.clone()) {
            dirs.push(p);
        }
    };

    if let Some(home) = glib::home_dir().to_str() {
        push_dir(PathBuf::from(format!("{home}/.local/share/sounds")));
    }
    if let Ok(xdg) = std::env::var("XDG_DATA_DIRS") {
        for base in xdg.split(':').filter(|s| !s.is_empty()) {
            push_dir(Path::new(base).join("sounds"));
        }
    }
    push_dir(PathBuf::from("/usr/local/share/sounds"));
    push_dir(PathBuf::from("/usr/share/sounds"));
    dirs
}

/// Discovers installed XDG sound themes that contain valid metadata and audio files.
pub fn discover_sound_themes() -> Vec<SoundTheme> {
    let dirs = sound_search_dirs();
    let mut seen = BTreeSet::new();
    let mut discovered = Vec::new();

    for dir in &dirs {
        let Ok(entries) = std::fs::read_dir(dir) else {
            continue;
        };
        for entry in entries.flatten() {
            let path = entry.path();
            if !path.is_dir() {
                continue;
            }
            let Some(id) = path.file_name().and_then(|s| s.to_str()).map(str::to_owned) else {
                continue;
            };
            if seen.contains(&id) {
                continue;
            }
            let Some(parsed) = parse_sound_theme(&path) else {
                continue;
            };
            let display_name = if id == "freedesktop" && parsed.name.eq_ignore_ascii_case("default")
            {
                "Freedesktop".to_owned()
            } else {
                parsed.name
            };
            let description = parsed
                .comment
                .unwrap_or_else(|| "Installed sound theme".to_owned());
            let preview_file = find_theme_preview_file(&path, &parsed.subdirs);

            seen.insert(id.clone());
            discovered.push(SoundTheme {
                id,
                name: display_name,
                description,
                preview_file,
            });
        }
    }

    if discovered.is_empty() {
        return Vec::new();
    }

    let default_preview = discovered
        .iter()
        .find(|t| t.id == "freedesktop")
        .or_else(|| discovered.first())
        .and_then(|t| t.preview_file.clone());

    let mut themes = Vec::with_capacity(discovered.len() + 1);
    themes.push(SoundTheme {
        id: "default".to_owned(),
        name: "Default".to_owned(),
        description: "System default sound theme".to_owned(),
        preview_file: default_preview,
    });
    themes.extend(discovered);
    themes
}

struct ParsedTheme {
    name: String,
    comment: Option<String>,
    subdirs: Vec<String>,
}

fn parse_sound_theme(theme_dir: &Path) -> Option<ParsedTheme> {
    let content = std::fs::read_to_string(theme_dir.join("index.theme")).ok()?;
    let mut in_section = false;
    let mut name = None;
    let mut comment = None;
    let mut subdirs: Vec<String> = Vec::new();
    let mut inherits = false;

    for raw in content.lines() {
        let line = raw.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        if line.starts_with('[') && line.ends_with(']') {
            in_section = line == "[Sound Theme]";
            continue;
        }
        if !in_section {
            continue;
        }
        if let Some((k, v)) = line.split_once('=') {
            let key = k.trim();
            let val = v.trim();
            if key == "Hidden" && val.eq_ignore_ascii_case("true") {
                return None;
            }
            if key == "Name" && !val.is_empty() {
                name = Some(val.to_owned());
            } else if key == "Comment" && !val.is_empty() {
                comment = Some(val.to_owned());
            } else if key == "Directories" && !val.is_empty() {
                subdirs = val
                    .split(',')
                    .map(str::trim)
                    .filter(|s| !s.is_empty())
                    .map(str::to_owned)
                    .collect();
            } else if key == "Inherits" && !val.is_empty() {
                inherits = true;
            }
        }
    }

    let name = name?;
    if subdirs.is_empty() {
        return None;
    }
    // Verify the theme actually contains at least one sound file (or inherits one).
    let has_audio = find_theme_preview_file(theme_dir, &subdirs).is_some() || inherits;
    has_audio.then_some(ParsedTheme {
        name,
        comment,
        subdirs,
    })
}

fn find_theme_preview_file(theme_dir: &Path, subdirs: &[String]) -> Option<PathBuf> {
    const PREFERRED: &[&str] = &[
        "bell.oga",
        "bell.ogg",
        "bell.wav",
        "dialog-information.oga",
        "complete.oga",
        "message.oga",
        "message-new-instant.oga",
    ];
    for sub in subdirs {
        let dir = theme_dir.join(sub);
        if !dir.is_dir() {
            continue;
        }
        for name in PREFERRED {
            let candidate = dir.join(name);
            if candidate.is_file() {
                return Some(candidate);
            }
        }
        if let Ok(entries) = std::fs::read_dir(&dir) {
            for entry in entries.flatten() {
                let p = entry.path();
                if p.is_file()
                    && p.extension()
                        .and_then(|e| e.to_str())
                        .is_some_and(|e| matches!(e, "oga" | "ogg" | "wav" | "flac"))
                {
                    return Some(p);
                }
            }
        }
    }
    None
}

/// Single-instance preview player for sound themes.
#[derive(Clone)]
pub struct ThemePreviewer {
    child: Rc<RefCell<Option<Child>>>,
    playing_id: Rc<RefCell<Option<String>>>,
    generation: Rc<Cell<u32>>,
}

impl ThemePreviewer {
    pub fn new() -> Self {
        Self {
            child: Rc::new(RefCell::new(None)),
            playing_id: Rc::new(RefCell::new(None)),
            generation: Rc::new(Cell::new(0)),
        }
    }

    pub fn playing_theme_id(&self) -> Option<String> {
        self.playing_id.borrow().clone()
    }

    pub fn stop(&self) {
        self.generation.set(self.generation.get().wrapping_add(1));
        *self.playing_id.borrow_mut() = None;
        if let Some(mut child) = self.child.borrow_mut().take() {
            let _ = child.kill();
            let _ = child.wait();
        }
    }

    pub fn play(
        &self,
        theme_id: &str,
        sound_file: &Path,
        on_finished: impl Fn(Option<String>) + 'static,
    ) -> Result<(), String> {
        self.stop();
        let child = Command::new("paplay")
            .arg("--property=media.role=event")
            .arg(sound_file)
            .stdin(Stdio::null())
            .stdout(Stdio::null())
            .stderr(Stdio::piped())
            .spawn()
            .map_err(|e| format!("Could not preview sound theme: {e}"))?;

        let gen = self.generation.get().wrapping_add(1);
        self.generation.set(gen);
        *self.playing_id.borrow_mut() = Some(theme_id.to_owned());
        *self.child.borrow_mut() = Some(child);

        let child_ref = self.child.clone();
        let playing_ref = self.playing_id.clone();
        let gen_ref = self.generation.clone();
        glib::timeout_add_local(std::time::Duration::from_millis(60), move || {
            if gen_ref.get() != gen {
                return glib::ControlFlow::Break;
            }
            let mut slot = child_ref.borrow_mut();
            let Some(child) = slot.as_mut() else {
                *playing_ref.borrow_mut() = None;
                on_finished(None);
                return glib::ControlFlow::Break;
            };
            match child.try_wait() {
                Ok(Some(status)) => {
                    let finished = slot.take();
                    drop(slot);
                    *playing_ref.borrow_mut() = None;
                    if status.success() {
                        on_finished(None);
                    } else {
                        let mut err = String::new();
                        if let Some(mut c) = finished {
                            if let Some(mut stderr) = c.stderr.take() {
                                use std::io::Read;
                                let _ = stderr.read_to_string(&mut err);
                            }
                        }
                        let msg = if err.trim().is_empty() {
                            "Theme preview playback failed.".to_owned()
                        } else {
                            err.trim().to_owned()
                        };
                        on_finished(Some(msg));
                    }
                    glib::ControlFlow::Break
                }
                Ok(None) => glib::ControlFlow::Continue,
                Err(e) => {
                    slot.take();
                    drop(slot);
                    *playing_ref.borrow_mut() = None;
                    on_finished(Some(format!("Theme preview error: {e}")));
                    glib::ControlFlow::Break
                }
            }
        });
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn discovers_default_and_freedesktop_themes() {
        let themes = discover_sound_themes();
        assert!(!themes.is_empty());
        assert_eq!(themes[0].id, "default");
        assert_eq!(themes[0].name, "Default");
    }

    #[test]
    fn rejects_invalid_or_hidden_theme_metadata() {
        let base = std::env::temp_dir().join("aurel_sound_theme_test");
        let _ = std::fs::remove_dir_all(&base);
        std::fs::create_dir_all(base.join("stereo")).unwrap();
        std::fs::write(
            base.join("index.theme"),
            "[Sound Theme]\nName=HiddenOne\nHidden=true\nDirectories=stereo\n",
        )
        .unwrap();
        assert!(parse_sound_theme(&base).is_none());

        std::fs::write(
            base.join("index.theme"),
            "[Sound Theme]\nName=NoFiles\nDirectories=stereo\n",
        )
        .unwrap();
        assert!(parse_sound_theme(&base).is_none());

        let _ = std::fs::remove_dir_all(&base);
    }
}
