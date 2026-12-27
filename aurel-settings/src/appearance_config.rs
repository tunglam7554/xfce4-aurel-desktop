//! GTK3 theme discovery and persistence for the current XFCE session.

use gtk::prelude::*;
use std::collections::{BTreeMap, BTreeSet};
use std::ffi::{c_char, c_int, c_ulong, CStr, CString};
use std::path::{Path, PathBuf};
use std::sync::OnceLock;

#[derive(Clone, Debug)]
pub struct Theme {
    pub id: String,
    pub name: String,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AppearanceMode {
    System,
    Light,
    Dark,
}

#[link(name = "xfconf-0")]
extern "C" {
    fn xfconf_init(error: *mut *mut gtk::glib::ffi::GError) -> gtk::glib::ffi::gboolean;
    fn xfconf_channel_get(channel_name: *const i8) -> *mut std::ffi::c_void;
    fn xfconf_channel_set_string(
        channel: *mut std::ffi::c_void,
        property: *const i8,
        value: *const i8,
    ) -> gtk::glib::ffi::gboolean;
    fn xfconf_channel_get_properties(
        channel: *mut std::ffi::c_void,
        property_base: *const i8,
    ) -> *mut std::ffi::c_void;
}

#[link(name = "X11")]
extern "C" {
    fn XOpenDisplay(name: *const c_char) -> *mut std::ffi::c_void;
    fn XCloseDisplay(display: *mut std::ffi::c_void) -> c_int;
    fn XSync(display: *mut std::ffi::c_void, discard: c_int) -> c_int;
    fn XFreeCursor(display: *mut std::ffi::c_void, cursor: c_ulong) -> c_int;
}

#[link(name = "Xcursor")]
extern "C" {
    fn XcursorGetDefaultSize(display: *mut std::ffi::c_void) -> c_int;
    fn XcursorLibraryLoadImages(
        name: *const c_char,
        theme: *const c_char,
        size: c_int,
    ) -> *mut std::ffi::c_void;
    fn XcursorImagesLoadCursor(
        display: *mut std::ffi::c_void,
        images: *mut std::ffi::c_void,
    ) -> c_ulong;
    fn XcursorImagesDestroy(images: *mut std::ffi::c_void);
}

#[link(name = "Xfixes")]
extern "C" {
    fn XFixesQueryExtension(
        display: *mut std::ffi::c_void,
        event_base: *mut c_int,
        error_base: *mut c_int,
    ) -> c_int;
    fn XFixesQueryVersion(
        display: *mut std::ffi::c_void,
        major_version: *mut c_int,
        minor_version: *mut c_int,
    ) -> c_int;
    fn XFixesSetCursorName(
        display: *mut std::ffi::c_void,
        cursor: c_ulong,
        name: *const c_char,
    );
    fn XFixesChangeCursorByName(
        display: *mut std::ffi::c_void,
        cursor: c_ulong,
        name: *const c_char,
    );
}

#[link(name = "glib-2.0")]
extern "C" {
    fn g_hash_table_foreach(
        table: *mut std::ffi::c_void,
        function: unsafe extern "C" fn(*mut std::ffi::c_void, *mut std::ffi::c_void, *mut std::ffi::c_void),
        user_data: *mut std::ffi::c_void,
    );
    fn g_hash_table_destroy(table: *mut std::ffi::c_void);
}

#[link(name = "gobject-2.0")]
extern "C" {
    fn g_value_get_string(value: *const std::ffi::c_void) -> *const i8;
}

static XFCONF_READY: OnceLock<Result<(), String>> = OnceLock::new();

pub fn gtk_themes() -> Vec<Theme> {
    discover_themes(theme_dirs(), |dir| {
        let gtk3 = dir.join("gtk-3.0");
        gtk3.join("gtk.css").is_file() || gtk3.join("gtk.gresource").is_file()
    })
}

pub fn icon_themes() -> Vec<Theme> {
    discover_themes(icon_dirs(), |dir| {
        let index = dir.join("index.theme");
        !dir.join("cursors").is_dir()
            && std::fs::read_to_string(index).is_ok_and(|contents| {
                contents
                    .lines()
                    .any(|line| line.trim().starts_with("Directories="))
            })
    })
}

pub fn cursor_themes() -> Vec<Theme> {
    discover_themes(icon_dirs(), |dir| {
        dir.join("index.theme").is_file() && dir.join("cursors").is_dir()
    })
}

pub fn current_gtk_theme() -> Option<String> {
    gtk::Settings::default()?.gtk_theme_name().map(|s| s.to_string())
}

pub fn current_icon_theme() -> Option<String> {
    gtk::Settings::default()?.gtk_icon_theme_name().map(|s| s.to_string())
}

pub fn current_cursor_theme() -> Option<String> {
    gtk::Settings::default()?.gtk_cursor_theme_name().map(|s| s.to_string())
}

pub fn available_font_families() -> Vec<String> {
    let context = gtk::Label::new(None).create_pango_context();
    let mut families = context
        .font_map()
        .map(|font_map| {
            font_map
                .list_families()
                .into_iter()
                .map(|family| family.name().to_string())
                .collect::<Vec<_>>()
        })
        .unwrap_or_default();
    families.sort_by_key(|name| name.to_lowercase());
    families.dedup_by(|left, right| left.eq_ignore_ascii_case(right));
    families
}

pub fn current_interface_font() -> Option<(String, f64)> {
    let font_name = gtk::Settings::default()?.gtk_font_name()?;
    let description = gtk::pango::FontDescription::from_string(&font_name);
    let family = description.family()?.to_string();
    let size = description.size() as f64 / gtk::pango::SCALE as f64;
    (size > 0.0).then_some((family, size))
}

pub fn current_wallpaper() -> Option<PathBuf> {
    if let Some(path) = xfconf_wallpaper() {
        return Some(path);
    }
    saved_xfce_wallpaper()
}

fn xfconf_wallpaper() -> Option<PathBuf> {
    let ready = XFCONF_READY.get_or_init(|| {
        if unsafe { xfconf_init(std::ptr::null_mut()) } != 0 {
            Ok(())
        } else {
            Err("XFCE configuration service is unavailable.".to_string())
        }
    });
    if ready.is_err() {
        return None;
    }
    let channel_name = CString::new("xfce4-desktop").ok()?;
    let backdrop = CString::new("/backdrop").ok()?;
    let channel = unsafe { xfconf_channel_get(channel_name.as_ptr()) };
    if channel.is_null() {
        return None;
    }
    let properties = unsafe { xfconf_channel_get_properties(channel, backdrop.as_ptr()) };
    if properties.is_null() {
        return None;
    }
    let mut paths = Vec::<(u8, PathBuf)>::new();
    unsafe {
        g_hash_table_foreach(
            properties,
            collect_wallpaper_property,
            (&mut paths as *mut Vec<(u8, PathBuf)>).cast(),
        );
        g_hash_table_destroy(properties);
    }
    paths.sort_by(|left, right| left.0.cmp(&right.0).then_with(|| left.1.cmp(&right.1)));
    paths.into_iter().map(|(_, path)| path).find(|path| path.is_file())
}

unsafe extern "C" fn collect_wallpaper_property(
    key: *mut std::ffi::c_void,
    value: *mut std::ffi::c_void,
    user_data: *mut std::ffi::c_void,
) {
    if key.is_null() || value.is_null() || user_data.is_null() {
        return;
    }
    let key = CStr::from_ptr(key.cast()).to_string_lossy();
    let priority = if key.ends_with("/last-image") {
        0
    } else if key.ends_with("/image-path") {
        1
    } else {
        return;
    };
    let path = g_value_get_string(value);
    if path.is_null() {
        return;
    }
    let path = PathBuf::from(CStr::from_ptr(path).to_string_lossy().into_owned());
    let paths = &mut *user_data.cast::<Vec<(u8, PathBuf)>>();
    paths.push((priority, path));
}

fn saved_xfce_wallpaper() -> Option<PathBuf> {
    let config_home = std::env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|home| PathBuf::from(home).join(".config")))?;
    let config = config_home.join("xfce4/xfconf/xfce-perchannel-xml/xfce4-desktop.xml");
    let contents = std::fs::read_to_string(config).ok()?;
    let mut candidates = Vec::new();
    for tag in contents.split("<property").skip(1).filter_map(|tail| tail.split('>').next()) {
        let is_wallpaper = tag.contains("name=\"last-image\"") || tag.contains("name=\"image-path\"");
        if !is_wallpaper {
            continue;
        }
        if let Some(value) = xml_attribute(tag, "value") {
            let path = value.replace("&amp;", "&").replace("&quot;", "\"");
            candidates.push((!tag.contains("name=\"last-image\""), PathBuf::from(path)));
        }
    }
    candidates.sort_by_key(|candidate| candidate.0);
    candidates.into_iter().map(|(_, path)| path).find(|path| path.is_file())
}

fn xml_attribute(tag: &str, attribute: &str) -> Option<String> {
    let rest = tag.split_once(&format!("{attribute}=\""))?.1;
    Some(rest.split_once('"')?.0.to_string())
}

pub fn apply_gtk_theme(name: &str) -> Result<(), String> {
    ensure_available(&gtk_themes(), name, "GTK theme")?;
    let settings = gtk::Settings::default().ok_or("GTK settings are unavailable")?;
    set_xfconf_string("/Net/ThemeName", name)?;
    settings.set_gtk_theme_name(Some(name));
    if has_xfwm4_theme(name) {
        let _ = set_xfconf_channel_string("xfwm4", "/general/theme", name);
    }
    apply_flatpak_gtk_theme(name);
    Ok(())
}

pub fn apply_icon_theme(name: &str) -> Result<(), String> {
    ensure_available(&icon_themes(), name, "icon theme")?;
    let settings = gtk::Settings::default().ok_or("GTK settings are unavailable")?;
    set_xfconf_string("/Net/IconThemeName", name)?;
    settings.set_gtk_icon_theme_name(Some(name));
    Ok(())
}

pub fn apply_cursor_theme(name: &str) -> Result<(), String> {
    ensure_available(&cursor_themes(), name, "cursor theme")?;
    if name.contains('\n') || name.contains('\r') {
        return Err("The cursor theme name contains unsupported characters.".into());
    }
    let settings = gtk::Settings::default().ok_or("GTK settings are unavailable")?;

    // 1. XFCE session setting: what xfsettingsd and the rest of the desktop follow.
    set_xfconf_string("/Gtk/CursorThemeName", name)?;
    // 2. This app.
    settings.set_gtk_cursor_theme_name(Some(name));
    // 3. Xcursor default for non-GTK apps: best effort, never blocks 1 and 2.
    if let Err(error) = write_xcursor_default_theme(name) {
        eprintln!("[cursor] {error}");
    }
    // Replace already-created, named X11 cursor resources too. Without this,
    // some running applications keep their old cursor objects until restart.
    refresh_existing_x11_cursors(name);
    Ok(())
}

pub fn apply_interface_font(family: &str, size: f64) -> Result<(), String> {
    let family = family.trim();
    if family.is_empty() || family.contains(['\n', '\r']) {
        return Err("Choose a valid interface font.".into());
    }
    if !size.is_finite() || !(6.0..=72.0).contains(&size) {
        return Err("Font size must be between 6 and 72 points.".into());
    }
    let generic_family = ["sans", "serif", "monospace"]
        .iter()
        .any(|generic| family.eq_ignore_ascii_case(generic));
    if !generic_family
        && !available_font_families()
            .iter()
            .any(|installed| installed.eq_ignore_ascii_case(family))
    {
        return Err(format!("The font family “{family}” is not installed."));
    }

    let settings = gtk::Settings::default().ok_or("GTK settings are unavailable")?;
    let current = settings
        .gtk_font_name()
        .map(|name| name.to_string())
        .unwrap_or_else(|| "Sans 10".into());
    let mut description = gtk::pango::FontDescription::from_string(&current);
    description.set_family(family);
    description.set_size((size * gtk::pango::SCALE as f64).round() as i32);
    let font_name = description.to_string();

    set_xfconf_string("/Gtk/FontName", &font_name)?;
    settings.set_gtk_font_name(Some(&font_name));
    Ok(())
}

/// Writes `~/.local/share/icons/default/index.theme` so non-GTK apps (Xcursor)
/// inherit the chosen cursor theme.
fn write_xcursor_default_theme(name: &str) -> Result<(), String> {
    let data_home = std::env::var_os("XDG_DATA_HOME")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|home| PathBuf::from(home).join(".local/share")))
        .unwrap_or_else(|| PathBuf::from(".local/share"));
    let directory = data_home.join("icons/default");
    let path = directory.join("index.theme");

    if std::fs::symlink_metadata(&directory).is_ok_and(|metadata| metadata.file_type().is_symlink()) {
        return Err("The Xcursor default theme directory is a symbolic link; it was left unchanged.".into());
    }
    if std::fs::symlink_metadata(&path).is_ok_and(|metadata| metadata.file_type().is_symlink()) {
        return Err("The Xcursor default theme file is a symbolic link; it was left unchanged.".into());
    }

    let original = match std::fs::read_to_string(&path) {
        Ok(text) => text,
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => String::new(),
        Err(error) => return Err(format!("Could not read the Xcursor default theme: {error}")),
    };
    let updated = update_xcursor_theme_index(&original, name);
    std::fs::create_dir_all(&directory)
        .map_err(|error| format!("Could not create the Xcursor default theme directory: {error}"))?;
    let temporary = path.with_extension(format!("theme.{}", std::process::id()));
    std::fs::write(&temporary, updated)
        .map_err(|error| format!("Could not save the Xcursor default theme: {error}"))?;
    if let Err(error) = std::fs::rename(&temporary, &path) {
        let _ = std::fs::remove_file(&temporary);
        return Err(format!("Could not update the Xcursor default theme: {error}"));
    }
    Ok(())
}

fn update_xcursor_theme_index(contents: &str, name: &str) -> String {
    let mut lines = Vec::new();
    let mut in_icon_theme = false;
    let mut found_icon_theme = false;
    let mut has_inherits = false;

    for line in contents.lines() {
        let trimmed = line.trim();
        if trimmed.starts_with('[') && trimmed.ends_with(']') {
            if in_icon_theme && !has_inherits {
                lines.push(format!("Inherits={name}"));
                has_inherits = true;
            }
            in_icon_theme = trimmed == "[Icon Theme]";
            found_icon_theme |= in_icon_theme;
            lines.push(line.to_owned());
        } else if in_icon_theme
            && trimmed
                .split_once('=')
                .is_some_and(|(key, _)| key.trim() == "Inherits")
        {
            if !has_inherits {
                lines.push(format!("Inherits={name}"));
                has_inherits = true;
            }
        } else {
            lines.push(line.to_owned());
        }
    }

    if in_icon_theme && !has_inherits {
        lines.push(format!("Inherits={name}"));
    }
    if !found_icon_theme {
        if !lines.is_empty() && !lines.last().is_some_and(String::is_empty) {
            lines.push(String::new());
        }
        lines.push("[Icon Theme]".into());
        lines.push("Name=Default".into());
        lines.push(format!("Inherits={name}"));
    }
    let mut updated = lines.join("\n");
    updated.push('\n');
    updated
}

fn refresh_existing_x11_cursors(theme: &str) {
    if std::env::var_os("DISPLAY").is_none() {
        return;
    }
    let Ok(theme_name) = CString::new(theme) else {
        return;
    };
    let display = unsafe { XOpenDisplay(std::ptr::null()) };
    if display.is_null() {
        return;
    }

    let mut event_base = 0;
    let mut error_base = 0;
    let has_xfixes = unsafe {
        XFixesQueryExtension(display, &mut event_base, &mut error_base) != 0
    };
    let mut major_version = 0;
    let mut minor_version = 0;
    let supports_named_cursor_update = has_xfixes
        && unsafe { XFixesQueryVersion(display, &mut major_version, &mut minor_version) != 0 }
        && major_version >= 2;
    if !supports_named_cursor_update {
        unsafe { XCloseDisplay(display) };
        return;
    }

    let size = unsafe { XcursorGetDefaultSize(display) }.max(1);
    for name in cursor_names_for_theme(theme) {
        let Ok(name_c) = CString::new(name.as_str()) else {
            continue;
        };
        let images = unsafe {
            XcursorLibraryLoadImages(name_c.as_ptr(), theme_name.as_ptr(), size)
        };
        if images.is_null() {
            continue;
        }
        let cursor = unsafe { XcursorImagesLoadCursor(display, images) };
        if cursor != 0 {
            unsafe {
                XFixesSetCursorName(display, cursor, name_c.as_ptr());
                XFixesChangeCursorByName(display, cursor, name_c.as_ptr());
                XFreeCursor(display, cursor);
            }
        }
        unsafe { XcursorImagesDestroy(images) };
    }
    unsafe {
        XSync(display, 0);
        XCloseDisplay(display);
    }
}

fn cursor_names_for_theme(theme: &str) -> Vec<String> {
    let search_dirs = icon_dirs();
    let mut pending = vec![theme.to_owned(), "default".into()];
    let mut visited = BTreeSet::new();
    let mut names = BTreeSet::new();

    while let Some(theme_id) = pending.pop() {
        if !visited.insert(theme_id.clone()) {
            continue;
        }
        for theme_dir in search_dirs.iter().map(|base| base.join(&theme_id)) {
            let cursor_dir = theme_dir.join("cursors");
            if let Ok(entries) = std::fs::read_dir(&cursor_dir) {
                for entry in entries.flatten() {
                    let path = entry.path();
                    if !path.is_file() {
                        continue;
                    }
                    if let Some(name) = path.file_name().and_then(|name| name.to_str()) {
                        names.insert(name.to_owned());
                    }
                }
            }
            if let Ok(contents) = std::fs::read_to_string(theme_dir.join("index.theme")) {
                pending.extend(cursor_theme_inherits(&contents));
            }
        }
    }

    names.into_iter().collect()
}

fn cursor_theme_inherits(contents: &str) -> Vec<String> {
    let mut in_icon_theme = false;
    for line in contents.lines() {
        let line = line.trim();
        if line.starts_with('[') && line.ends_with(']') {
            in_icon_theme = line == "[Icon Theme]";
        } else if in_icon_theme {
            if let Some((key, value)) = line.split_once('=') {
                if key.trim() == "Inherits" {
                    return value
                        .split([',', ';', ':'])
                        .map(str::trim)
                        .filter(|name| !name.is_empty())
                        .map(str::to_owned)
                        .collect();
                }
            }
        }
    }
    Vec::new()
}

pub fn current_mode() -> AppearanceMode {
    match read_mode_override() {
        Some(true) => AppearanceMode::Dark,
        Some(false) => AppearanceMode::Light,
        None if interface_color_scheme().as_deref() == Some("prefer-dark") => {
            AppearanceMode::Dark
        }
        None if interface_color_scheme().as_deref() == Some("prefer-light") => {
            AppearanceMode::Light
        }
        None if gtk::Settings::default()
            .is_some_and(|settings| settings.is_gtk_application_prefer_dark_theme()) => {
            AppearanceMode::Dark
        }
        None => AppearanceMode::System,
    }
}

pub fn apply_mode(mode: AppearanceMode) -> Result<(), String> {
    let settings = gtk::Settings::default().ok_or("GTK settings are unavailable")?;
    let interface_settings = interface_settings();
    let previous_scheme = interface_settings.as_ref().map(|s| s.string("color-scheme").to_string());
    if let Some(interface_settings) = interface_settings.as_ref() {
        match mode {
            AppearanceMode::System => interface_settings.reset("color-scheme"),
            AppearanceMode::Light => interface_settings
                .set_string("color-scheme", "prefer-light")
                .map_err(|error| format!("Could not save the system color preference: {error}"))?,
            AppearanceMode::Dark => interface_settings
                .set_string("color-scheme", "prefer-dark")
                .map_err(|error| format!("Could not save the system color preference: {error}"))?,
        }
    }
    if let Err(error) = write_mode_override(mode) {
        if let (Some(settings), Some(previous)) = (interface_settings.as_ref(), previous_scheme.as_deref()) {
            if previous == "default" {
                settings.reset("color-scheme");
            } else {
                let _ = settings.set_string("color-scheme", previous);
            }
        }
        return Err(error);
    }
    // GTK3 exposes this preference to the active application. It requests a
    // dark variant from a theme when that theme provides one.
    match mode {
        AppearanceMode::System => settings.reset_property("gtk-application-prefer-dark-theme"),
        AppearanceMode::Light => settings.set_gtk_application_prefer_dark_theme(false),
        AppearanceMode::Dark => settings.set_gtk_application_prefer_dark_theme(true),
    }
    Ok(())
}

fn interface_settings() -> Option<gtk::gio::Settings> {
    let source = gtk::gio::SettingsSchemaSource::default()?;
    let schema = source.lookup("org.gnome.desktop.interface", true)?;
    if !schema.has_key("color-scheme") {
        return None;
    }
    Some(gtk::gio::Settings::new_full(
        &schema,
        None::<&gtk::gio::SettingsBackend>,
        None,
    ))
}

fn interface_color_scheme() -> Option<String> {
    interface_settings().map(|settings| settings.string("color-scheme").to_string())
}

fn ensure_available(themes: &[Theme], name: &str, kind: &str) -> Result<(), String> {
    if themes.iter().any(|theme| theme.id == name) {
        Ok(())
    } else {
        Err(format!("The selected {kind} is no longer installed."))
    }
}

fn apply_flatpak_gtk_theme(name: &str) {
    let theme = name.to_string();
    std::thread::spawn(move || {
        let env_arg = format!("--env=GTK_THEME={theme}");
        let _ = std::process::Command::new("flatpak")
            .args([
                "override",
                "--user",
                "--filesystem=~/.themes:ro",
                "--filesystem=xdg-data/themes:ro",
                &env_arg,
            ])
            .output();
    });
}

fn has_xfwm4_theme(name: &str) -> bool {
    let mut dirs: Vec<PathBuf> = Vec::new();
    if let Some(home) = std::env::var_os("HOME").map(PathBuf::from) {
        dirs.push(home.join(".themes"));
        dirs.push(home.join(".local/share/themes"));
    }
    dirs.push(PathBuf::from("/usr/share/themes"));
    dirs.into_iter().any(|dir| dir.join(name).join("xfwm4").is_dir())
}

fn set_xfconf_string(property: &str, value: &str) -> Result<(), String> {
    set_xfconf_channel_string("xsettings", property, value)
}

fn set_xfconf_channel_string(channel: &str, property: &str, value: &str) -> Result<(), String> {
    let ready = XFCONF_READY.get_or_init(|| {
        // Passing a null GError pointer avoids leaking an allocated error; the
        // UI reports a useful generic error if the service cannot be reached.
        if unsafe { xfconf_init(std::ptr::null_mut()) } != 0 {
            Ok(())
        } else {
            Err("XFCE configuration service is unavailable.".to_string())
        }
    });
    ready.as_ref().map_err(Clone::clone)?;

    let channel_name = CString::new(channel).map_err(|e| e.to_string())?;
    let property = CString::new(property).map_err(|e| e.to_string())?;
    let value = CString::new(value).map_err(|e| e.to_string())?;
    let channel = unsafe { xfconf_channel_get(channel_name.as_ptr()) };
    if channel.is_null() {
        return Err("Could not open the XFCE appearance settings channel.".into());
    }
    let success = unsafe { xfconf_channel_set_string(channel, property.as_ptr(), value.as_ptr()) };
    if success != 0 {
        Ok(())
    } else {
        Err("XFCE could not save this appearance setting.".into())
    }
}

fn theme_dirs() -> Vec<PathBuf> {
    let mut dirs = data_theme_dirs("themes");
    if let Some(home) = std::env::var_os("HOME") {
        dirs.push(PathBuf::from(home).join(".themes"));
    }
    dirs
}

fn icon_dirs() -> Vec<PathBuf> {
    let mut dirs = data_theme_dirs("icons");
    if let Some(home) = std::env::var_os("HOME") {
        dirs.push(PathBuf::from(home).join(".icons"));
    }
    dirs
}

fn data_theme_dirs(subdir: &str) -> Vec<PathBuf> {
    let home_data = std::env::var_os("XDG_DATA_HOME")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|home| PathBuf::from(home).join(".local/share")));
    let data_dirs = std::env::var_os("XDG_DATA_DIRS")
        .unwrap_or_else(|| "/usr/local/share:/usr/share".into());

    let mut dirs = Vec::new();
    if let Some(home_data) = home_data {
        dirs.push(home_data.join(subdir));
    }
    dirs.extend(std::env::split_paths(&data_dirs).map(|path| path.join(subdir)));
    dirs
}

fn discover_themes(dirs: Vec<PathBuf>, is_theme: impl Fn(&Path) -> bool) -> Vec<Theme> {
    let mut found = BTreeMap::<String, Theme>::new();
    for base in dirs {
        let Ok(entries) = std::fs::read_dir(base) else {
            continue;
        };
        for entry in entries.flatten() {
            let path = entry.path();
            if !path.is_dir() || !is_theme(&path) {
                continue;
            }
            let Some(id) = path.file_name().and_then(|name| name.to_str()).map(str::to_owned) else {
                continue;
            };
            if id.starts_with('.') {
                continue;
            }
            let name = theme_display_name(&path).unwrap_or_else(|| id.clone());
            found.entry(id.clone()).or_insert(Theme { id, name });
        }
    }
    found.into_values().collect()
}

fn theme_display_name(path: &Path) -> Option<String> {
    let contents = std::fs::read_to_string(path.join("index.theme")).ok()?;
    let mut in_name_section = false;
    for line in contents.lines() {
        let line = line.trim();
        if line.starts_with('[') && line.ends_with(']') {
            in_name_section = line == "[Desktop Entry]" || line == "[Icon Theme]";
        } else if in_name_section {
            if let Some(value) = line.strip_prefix("Name=") {
                let name = value.trim().to_string();
                if !name.is_empty() {
                    return Some(name);
                }
            }
        }
    }
    None
}

fn mode_file() -> PathBuf {
    let config_home = std::env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|home| PathBuf::from(home).join(".config")))
        .unwrap_or_else(|| PathBuf::from(".config"));
    config_home.join("gtk-3.0/settings.ini")
}

fn read_mode_override() -> Option<bool> {
    let text = std::fs::read_to_string(mode_file()).ok()?;
    let mut in_settings = false;
    for line in text.lines() {
        let line = line.trim();
        if line.starts_with('[') && line.ends_with(']') {
            in_settings = line == "[Settings]";
        } else if in_settings {
            if let Some((key, value)) = line.split_once('=') {
                if key.trim() == "gtk-application-prefer-dark-theme" {
                    return match value.trim().to_ascii_lowercase().as_str() {
                        "true" | "1" | "yes" => Some(true),
                        "false" | "0" | "no" => Some(false),
                        _ => None,
                    };
                }
            }
        }
    }
    None
}

fn write_mode_override(mode: AppearanceMode) -> Result<(), String> {
    let path = mode_file();
    let original = match std::fs::read_to_string(&path) {
        Ok(text) => text,
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => String::new(),
        Err(error) => return Err(format!("Could not read GTK settings: {error}")),
    };

    let mut lines: Vec<String> = original.lines().map(str::to_owned).collect();
    let mut in_settings = false;
    lines.retain(|line| {
        let trimmed = line.trim();
        if trimmed.starts_with('[') && trimmed.ends_with(']') {
            in_settings = trimmed == "[Settings]";
            return true;
        }
        !(in_settings
            && trimmed
                .split_once('=')
                .is_some_and(|(key, _)| key.trim() == "gtk-application-prefer-dark-theme"))
    });

    let mut settings_start = None;
    let mut settings_end = lines.len();
    for (index, line) in lines.iter().enumerate() {
        let section = line.trim();
        if section.starts_with('[') && section.ends_with(']') {
            if section == "[Settings]" {
                settings_start = Some(index);
                settings_end = lines.len();
            } else if settings_start.is_some() && settings_end == lines.len() {
                settings_end = index;
                break;
            }
        }
    }

    if mode != AppearanceMode::System {
        let setting = format!(
            "gtk-application-prefer-dark-theme={}",
            if mode == AppearanceMode::Dark { "true" } else { "false" }
        );
        if let Some(start) = settings_start {
            let insertion = settings_end.min(lines.len());
            lines.insert(insertion.max(start + 1), setting);
        } else {
            if !lines.is_empty() && !lines.last().is_some_and(String::is_empty) {
                lines.push(String::new());
            }
            lines.push("[Settings]".into());
            lines.push(setting);
        }
    }

    let mut data = lines.join("\n");
    if !data.is_empty() {
        data.push('\n');
    }
    let parent = path.parent().ok_or("GTK settings path is invalid")?;
    std::fs::create_dir_all(parent).map_err(|error| format!("Could not create GTK settings directory: {error}"))?;
    let temp = path.with_extension(format!("ini.{}", std::process::id()));
    std::fs::write(&temp, data).map_err(|error| format!("Could not write GTK settings: {error}"))?;
    if let Err(error) = std::fs::rename(&temp, &path) {
        let _ = std::fs::remove_file(&temp);
        return Err(format!("Could not save GTK settings: {error}"));
    }
    Ok(())
}
