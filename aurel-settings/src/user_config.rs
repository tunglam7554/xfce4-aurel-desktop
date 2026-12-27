use gtk::gdk_pixbuf::{InterpType, Pixbuf};
use gtk::gio;
use gtk::glib;
use gtk::prelude::ToVariant;
use std::path::{Path, PathBuf};
use std::process::Command;

const ACCOUNTS_DEST: &str = "org.freedesktop.Accounts";
const ACCOUNTS_PATH: &str = "/org/freedesktop/Accounts";
const ACCOUNTS_IFACE: &str = "org.freedesktop.Accounts";
const ACCOUNTS_USER_IFACE: &str = "org.freedesktop.Accounts.User";
const DBUS_PROPS_IFACE: &str = "org.freedesktop.DBus.Properties";
const AVATAR_SIZE: i32 = 512;

#[derive(Clone, Debug)]
pub struct UserInfo {
    pub username: String,
    pub uid: u32,
    pub home_dir: PathBuf,
    pub real_name: String,
    pub first_name: String,
    pub last_name: String,
    pub account_type: Option<String>,
    pub avatar_path: Option<PathBuf>,
    pub accounts_service_available: bool,
    pub accounts_object_path: Option<String>,
}

impl UserInfo {
    pub fn display_name(&self) -> &str {
        if !self.real_name.trim().is_empty() {
            self.real_name.trim()
        } else {
            &self.username
        }
    }
}

#[derive(Clone, Debug)]
pub struct UpdateResult {
    pub message: String,
    pub warnings: Vec<String>,
}

#[derive(Clone, Debug)]
pub struct AvatarUpdateResult {
    pub path: Option<PathBuf>,
    pub warnings: Vec<String>,
}

/// Splits a full name into `(first_name, last_name)` at the first whitespace.
pub fn split_full_name(full: &str) -> (String, String) {
    let trimmed = full.trim();
    match trimmed.split_once(char::is_whitespace) {
        Some((first, rest)) => (first.trim().to_string(), rest.trim().to_string()),
        None => (trimmed.to_string(), String::new()),
    }
}

/// Returns up to 2 uppercase initials derived from the display name or username.
pub fn initials(display_name: &str, username: &str) -> String {
    let source = if !display_name.trim().is_empty() {
        display_name.trim()
    } else {
        username.trim()
    };
    let mut out = String::new();
    for word in source.split_whitespace().take(2) {
        if let Some(ch) = word.chars().next() {
            for upper in ch.to_uppercase() {
                out.push(upper);
            }
        }
    }
    if out.is_empty() {
        "?".to_string()
    } else {
        out
    }
}

/// Validates a full name before writing it to GECOS / AccountsService.
pub fn validate_full_name(name: &str) -> Result<String, String> {
    let trimmed = name.trim();
    if trimmed.is_empty() {
        return Err("Display name cannot be empty.".to_string());
    }
    if trimmed.len() > 128 {
        return Err("Display name is too long (maximum 128 characters).".to_string());
    }
    if trimmed.chars().any(|c| c == ',' || c == ':' || c.is_control()) {
        return Err(
            "Display name cannot contain commas, colons, or control characters.".to_string(),
        );
    }
    Ok(trimmed.to_string())
}

/// Loads the currently logged-in user's account information from `getent passwd`
/// and AccountsService (when available).
pub fn current_user() -> Result<UserInfo, String> {
    let username = current_username()?;
    let entry = getent_passwd(&username)?;
    let (first_name, last_name) = split_full_name(&entry.gecos_name);

    let mut info = UserInfo {
        username: username.clone(),
        uid: entry.uid,
        home_dir: entry.home_dir.clone(),
        real_name: entry.gecos_name,
        first_name,
        last_name,
        account_type: detect_account_type_from_groups(&username, entry.uid),
        avatar_path: None,
        accounts_service_available: false,
        accounts_object_path: None,
    };

    if let Some((conn, obj_path)) = accounts_user_object(&username) {
        info.accounts_service_available = true;
        info.accounts_object_path = Some(obj_path.clone());

        if let Some(real_name) = dbus_get_string(&conn, &obj_path, "RealName") {
            if !real_name.trim().is_empty() {
                let (first, last) = split_full_name(&real_name);
                info.real_name = real_name;
                info.first_name = first;
                info.last_name = last;
            }
        }
        if let Some(account_type) = dbus_get_i32(&conn, &obj_path, "AccountType") {
            info.account_type = Some(match account_type {
                1 => "Administrator".to_string(),
                _ => "Standard User".to_string(),
            });
        }
        if let Some(icon_file) = dbus_get_string(&conn, &obj_path, "IconFile") {
            let p = PathBuf::from(icon_file.trim());
            if p.is_file() && !icon_file.trim().is_empty() {
                info.avatar_path = Some(p);
            }
        }
    }

    if info.avatar_path.is_none() {
        info.avatar_path = fallback_face_path(&entry.home_dir);
    }

    Ok(info)
}

/// Validates and center-crops an image file into a square `Pixbuf` suitable for a profile avatar.
pub fn prepare_avatar_pixbuf(path: &Path, max_size: i32) -> Result<Pixbuf, String> {
    if !path.is_file() {
        return Err("The selected file does not exist or is not a regular file.".to_string());
    }
    let source = Pixbuf::from_file(path)
        .map_err(|err| format!("Unsupported or invalid image file: {err}"))?;
    let w = source.width();
    let h = source.height();
    if w <= 0 || h <= 0 {
        return Err("The selected image has invalid dimensions.".to_string());
    }

    let side = w.min(h);
    let src_x = (w - side) / 2;
    let src_y = (h - side) / 2;
    let cropped = source.new_subpixbuf(src_x, src_y, side, side);

    let target = side.min(max_size);
    if target == side {
        cropped
            .copy()
            .ok_or_else(|| "Could not copy the cropped avatar image.".to_string())
    } else {
        cropped
            .scale_simple(target, target, InterpType::Bilinear)
            .ok_or_else(|| "Could not resize the avatar image.".to_string())
    }
}

/// Saves the selected image to `~/.face` (square PNG) and synchronizes it with AccountsService.
pub fn apply_avatar(source_path: &Path, info: &UserInfo) -> Result<AvatarUpdateResult, String> {
    let pixbuf = prepare_avatar_pixbuf(source_path, AVATAR_SIZE)?;
    let face_path = info.home_dir.join(".face");
    let tmp_path = info.home_dir.join(".face.aurel-tmp");

    pixbuf
        .savev(&tmp_path, "png", &[])
        .map_err(|err| format!("Failed to write profile image: {err}"))?;

    // Make sure display managers / AccountsService can read ~/.face if needed.
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        let _ = std::fs::set_permissions(&tmp_path, std::fs::Permissions::from_mode(0o644));
    }

    std::fs::rename(&tmp_path, &face_path).map_err(|err| {
        let _ = std::fs::remove_file(&tmp_path);
        format!("Failed to save profile image to {}: {err}", face_path.display())
    })?;

    let mut warnings = Vec::new();
    if let Some((conn, obj_path)) = accounts_user_object(&info.username) {
        let face_str = face_path.to_string_lossy().to_string();
        if let Err(err) = dbus_set_icon_file(&conn, &obj_path, &face_str) {
            warnings.push(format!(
                "Saved ~/.face, but could not sync with AccountsService: {err}"
            ));
        }
    } else {
        warnings.push(
            "Saved ~/.face. AccountsService is not available in this session.".to_string(),
        );
    }

    Ok(AvatarUpdateResult {
        path: Some(face_path),
        warnings,
    })
}

/// Removes `~/.face` and clears the AccountsService icon file.
pub fn reset_avatar(info: &UserInfo) -> Result<AvatarUpdateResult, String> {
    let mut warnings = Vec::new();
    let face_path = info.home_dir.join(".face");
    match std::fs::remove_file(&face_path) {
        Ok(()) => {}
        Err(err) if err.kind() == std::io::ErrorKind::NotFound => {}
        Err(err) => {
            return Err(format!("Failed to remove {}: {err}", face_path.display()));
        }
    }

    if let Some((conn, obj_path)) = accounts_user_object(&info.username) {
        if let Err(err) = dbus_set_icon_file(&conn, &obj_path, "") {
            warnings.push(format!(
                "Removed ~/.face, but could not clear AccountsService icon: {err}"
            ));
        }
    } else {
        warnings.push(
            "Removed ~/.face. AccountsService is not available in this session.".to_string(),
        );
    }

    Ok(AvatarUpdateResult {
        path: None,
        warnings,
    })
}

/// Updates the user's real/display name via AccountsService, falling back to `chfn`.
/// Never edits `/etc/passwd` directly and never invokes a shell.
pub fn update_real_name(info: &UserInfo, new_full_name: &str) -> Result<UpdateResult, String> {
    let validated = validate_full_name(new_full_name)?;
    let mut warnings = Vec::new();

    if let Some((conn, obj_path)) = accounts_user_object(&info.username) {
        match dbus_set_real_name(&conn, &obj_path, &validated) {
            Ok(()) => {
                return Ok(UpdateResult {
                    message: "Personal information updated.".to_string(),
                    warnings,
                });
            }
            Err(err) => {
                if is_cancelled_error(&err) {
                    return Err("Authentication was cancelled.".to_string());
                }
                warnings.push(format!("AccountsService update failed ({err}); tried chfn."));
            }
        }
    }

    // Fallback: chfn -f <name> <username> (preserves room, phone, and other GECOS fields)
    let chfn_result = Command::new("chfn")
        .args(["-f", &validated, &info.username])
        .output();

    match chfn_result {
        Ok(output) if output.status.success() => {
            return Ok(UpdateResult {
                message: "Personal information updated.".to_string(),
                warnings,
            });
        }
        Ok(output) => {
            let stderr = String::from_utf8_lossy(&output.stderr).trim().to_string();
            // If permission denied, retry with pkexec
            let needs_auth = stderr.to_lowercase().contains("permission denied")
                || stderr.to_lowercase().contains("not permitted")
                || output.status.code() == Some(1);
            if needs_auth {
                match run_pkexec_chfn(&validated, &info.username) {
                    Ok(()) => {
                        return Ok(UpdateResult {
                            message: "Personal information updated.".to_string(),
                            warnings,
                        });
                    }
                    Err(err) => return Err(err),
                }
            }
            return Err(if stderr.is_empty() {
                "Failed to update personal information with chfn.".to_string()
            } else {
                format!("Failed to update personal information: {stderr}")
            });
        }
        Err(err) => Err(format!("Could not run chfn: {err}")),
    }
}

fn run_pkexec_chfn(full_name: &str, username: &str) -> Result<(), String> {
    let output = Command::new("pkexec")
        .args(["chfn", "-f", full_name, username])
        .output()
        .map_err(|err| format!("Could not launch pkexec for authorization: {err}"))?;

    if output.status.success() {
        return Ok(());
    }
    let stderr = String::from_utf8_lossy(&output.stderr).trim().to_string();
    if output.status.code() == Some(126) || is_cancelled_error(&stderr) {
        return Err("Authentication was cancelled.".to_string());
    }
    if stderr.is_empty() {
        Err("Authorization failed or permission was denied.".to_string())
    } else {
        Err(format!("Failed to update personal information: {stderr}"))
    }
}

fn is_cancelled_error(msg: &str) -> bool {
    let lower = msg.to_lowercase();
    lower.contains("cancel") || lower.contains("dismissed") || lower.contains("not authorized")
}

struct PasswdEntry {
    uid: u32,
    home_dir: PathBuf,
    gecos_name: String,
}

fn current_username() -> Result<String, String> {
    if let Ok(user) = std::env::var("USER") {
        let trimmed = user.trim();
        if !trimmed.is_empty() {
            return Ok(trimmed.to_string());
        }
    }
    if let Ok(user) = std::env::var("LOGNAME") {
        let trimmed = user.trim();
        if !trimmed.is_empty() {
            return Ok(trimmed.to_string());
        }
    }
    let output = Command::new("id")
        .arg("-un")
        .output()
        .map_err(|err| format!("Could not determine current username: {err}"))?;
    if !output.status.success() {
        return Err("Could not determine current username.".to_string());
    }
    let name = String::from_utf8_lossy(&output.stdout).trim().to_string();
    if name.is_empty() {
        Err("Current username is empty.".to_string())
    } else {
        Ok(name)
    }
}

fn getent_passwd(username: &str) -> Result<PasswdEntry, String> {
    let output = Command::new("getent")
        .args(["passwd", username])
        .output()
        .map_err(|err| format!("Could not read user account data: {err}"))?;
    if !output.status.success() {
        return Err(format!("User account “{username}” was not found."));
    }
    let line = String::from_utf8_lossy(&output.stdout);
    let line = line.lines().next().unwrap_or("").trim();
    let fields: Vec<&str> = line.split(':').collect();
    if fields.len() < 7 {
        return Err("Unexpected format returned by getent passwd.".to_string());
    }
    let uid: u32 = fields[2]
        .parse()
        .map_err(|_| "Could not parse user ID.".to_string())?;
    let gecos_name = fields[4].split(',').next().unwrap_or("").trim().to_string();
    let home_dir = PathBuf::from(fields[5]);

    Ok(PasswdEntry {
        uid,
        home_dir,
        gecos_name,
    })
}

fn detect_account_type_from_groups(username: &str, uid: u32) -> Option<String> {
    if uid == 0 {
        return Some("Administrator".to_string());
    }
    let output = Command::new("id").args(["-Gn", username]).output().ok()?;
    if !output.status.success() {
        return None;
    }
    let groups = String::from_utf8_lossy(&output.stdout);
    let is_admin = groups
        .split_whitespace()
        .any(|g| g == "sudo" || g == "wheel" || g == "admin");
    Some(if is_admin {
        "Administrator".to_string()
    } else {
        "Standard User".to_string()
    })
}

fn fallback_face_path(home_dir: &Path) -> Option<PathBuf> {
    for candidate in [".face", ".face.icon"] {
        let p = home_dir.join(candidate);
        if p.is_file() {
            return Some(p);
        }
    }
    None
}

// --- AccountsService D-Bus helpers (via GIO, no extra crates required) ---

fn accounts_user_object(username: &str) -> Option<(gio::DBusConnection, String)> {
    let conn = gio::bus_get_sync(gio::BusType::System, gio::Cancellable::NONE).ok()?;
    let args = glib::Variant::tuple_from_iter([username.to_variant()]);
    let reply = conn
        .call_sync(
            Some(ACCOUNTS_DEST),
            ACCOUNTS_PATH,
            ACCOUNTS_IFACE,
            "FindUserByName",
            Some(&args),
            None,
            gio::DBusCallFlags::NONE,
            5000,
            gio::Cancellable::NONE,
        )
        .ok()?;
    let obj_path = reply.child_value(0).str()?.to_string();
    Some((conn, obj_path))
}

fn dbus_get_string(conn: &gio::DBusConnection, obj_path: &str, prop: &str) -> Option<String> {
    let args = glib::Variant::tuple_from_iter([ACCOUNTS_USER_IFACE.to_variant(), prop.to_variant()]);
    let reply = conn
        .call_sync(
            Some(ACCOUNTS_DEST),
            obj_path,
            DBUS_PROPS_IFACE,
            "Get",
            Some(&args),
            None,
            gio::DBusCallFlags::NONE,
            5000,
            gio::Cancellable::NONE,
        )
        .ok()?;
    let inner = reply.child_value(0).as_variant()?;
    inner.str().map(str::to_owned)
}

fn dbus_get_i32(conn: &gio::DBusConnection, obj_path: &str, prop: &str) -> Option<i32> {
    let args = glib::Variant::tuple_from_iter([ACCOUNTS_USER_IFACE.to_variant(), prop.to_variant()]);
    let reply = conn
        .call_sync(
            Some(ACCOUNTS_DEST),
            obj_path,
            DBUS_PROPS_IFACE,
            "Get",
            Some(&args),
            None,
            gio::DBusCallFlags::NONE,
            5000,
            gio::Cancellable::NONE,
        )
        .ok()?;
    let inner = reply.child_value(0).as_variant()?;
    inner.get::<i32>()
}

fn dbus_set_icon_file(conn: &gio::DBusConnection, obj_path: &str, icon_path: &str) -> Result<(), String> {
    let args = glib::Variant::tuple_from_iter([icon_path.to_variant()]);
    conn.call_sync(
        Some(ACCOUNTS_DEST),
        obj_path,
        ACCOUNTS_USER_IFACE,
        "SetIconFile",
        Some(&args),
        None,
        gio::DBusCallFlags::ALLOW_INTERACTIVE_AUTHORIZATION,
        15_000,
        gio::Cancellable::NONE,
    )
    .map(|_| ())
    .map_err(|err| err.to_string())
}

fn dbus_set_real_name(conn: &gio::DBusConnection, obj_path: &str, real_name: &str) -> Result<(), String> {
    let args = glib::Variant::tuple_from_iter([real_name.to_variant()]);
    conn.call_sync(
        Some(ACCOUNTS_DEST),
        obj_path,
        ACCOUNTS_USER_IFACE,
        "SetRealName",
        Some(&args),
        None,
        gio::DBusCallFlags::ALLOW_INTERACTIVE_AUTHORIZATION,
        60_000,
        gio::Cancellable::NONE,
    )
    .map(|_| ())
    .map_err(|err| err.to_string())
}
