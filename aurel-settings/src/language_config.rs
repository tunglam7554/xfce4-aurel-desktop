//! Locale discovery and user-level language configuration.
//! Names come from glibc's own locale definitions; nothing is hardcoded.

use gtk::gio;
use gtk::glib;
use std::collections::HashSet;
use std::path::PathBuf;
use std::process::Command;

const BEGIN: &str = "# >>> aurel-settings locale >>>";
const END: &str = "# <<< aurel-settings locale <<<";
const FORMAT_VARS: [&str; 5] = ["LC_TIME", "LC_NUMERIC", "LC_MONETARY", "LC_PAPER", "LC_MEASUREMENT"];

#[derive(Clone)]
pub struct Locale {
    /// Canonical id such as `vi_VN.UTF-8` or `ca_ES.UTF-8@valencia`.
    pub id: String,
    pub native: String,
    pub english: String,
    pub installed: bool,
}

/// `vi_VN.utf8` and `vi_VN.UTF-8` (or a bare `vi_VN`) compare equal.
pub fn normalize(id: &str) -> String {
    let (base, modifier) = id.split_once('@').map_or((id, ""), |(b, m)| (b, m));
    let base = base.split('.').next().unwrap_or(base);
    if modifier.is_empty() {
        format!("{base}.UTF-8")
    } else {
        format!("{base}.UTF-8@{modifier}")
    }
}

/// Decodes glibc `<U1EBF>` escapes.
fn decode(raw: &str) -> String {
    let mut out = String::new();
    let mut rest = raw;
    while let Some(start) = rest.find("<U") {
        out.push_str(&rest[..start]);
        let tail = &rest[start + 2..];
        let decoded = tail.find('>').and_then(|end| {
            let ch = u32::from_str_radix(&tail[..end], 16).ok().and_then(char::from_u32)?;
            Some((ch, end))
        });
        match decoded {
            Some((ch, end)) => {
                out.push(ch);
                rest = &tail[end + 1..];
            }
            None => {
                out.push_str("<U");
                rest = tail;
            }
        }
    }
    out.push_str(rest);
    out
}

fn field(definition: &str, key: &str) -> Option<String> {
    definition.lines().find_map(|line| {
        let value = line.trim().strip_prefix(key)?;
        if !value.starts_with(char::is_whitespace) {
            return None;
        }
        let value = decode(value.trim().trim_matches('"'));
        (!value.is_empty()).then_some(value)
    })
}

fn describe(id: &str, installed: bool) -> Locale {
    let without_charset = id.replace(".UTF-8", "");
    let definition =
        std::fs::read_to_string(format!("/usr/share/i18n/locales/{without_charset}")).unwrap_or_default();
    let label = |language: Option<String>, country: Option<String>| match (language, country) {
        (Some(l), Some(c)) => Some(format!("{l} ({c})")),
        (Some(l), None) => Some(l),
        _ => None,
    };
    let english = label(field(&definition, "language"), field(&definition, "territory"))
        .unwrap_or_else(|| without_charset.clone());
    let native = label(field(&definition, "lang_name"), field(&definition, "country_name"))
        .unwrap_or_else(|| english.clone());
    Locale { id: id.to_owned(), native, english, installed }
}

/// Ids of the generated UTF-8 locales.
pub fn installed_ids() -> HashSet<String> {
    Command::new("locale")
        .arg("-a")
        .output()
        .map(|out| {
            String::from_utf8_lossy(&out.stdout)
                .lines()
                .filter(|l| l.to_lowercase().contains(".utf"))
                .map(normalize)
                .collect()
        })
        .unwrap_or_default()
}

/// Installed locales plus those the system supports but has not generated.
pub fn discover() -> Vec<Locale> {
    let installed = installed_ids();

    let mut ids = installed.clone();
    for line in std::fs::read_to_string("/usr/share/i18n/SUPPORTED").unwrap_or_default().lines() {
        let mut parts = line.split_whitespace();
        if let (Some(id), Some("UTF-8")) = (parts.next(), parts.next()) {
            ids.insert(normalize(id));
        }
    }
    ids.retain(|id| !id.starts_with("C.") && !id.starts_with("POSIX"));

    let mut list: Vec<Locale> = ids.iter().map(|id| describe(id, installed.contains(id))).collect();
    list.sort_by(|a, b| a.native.to_lowercase().cmp(&b.native.to_lowercase()).then(a.id.cmp(&b.id)));
    list
}

/// Human-readable name for one locale id.
pub fn display_name(id: &str) -> String {
    if id.is_empty() || id == "C" || id == "POSIX" || id.starts_with("C.") {
        return "Not set".to_owned();
    }
    describe(&normalize(id), true).native
}

fn xsessionrc() -> Result<PathBuf, String> {
    std::env::var_os("HOME")
        .map(|home| PathBuf::from(home).join(".xsessionrc"))
        .ok_or_else(|| "The home directory could not be found.".to_owned())
}

fn env_locale(name: &str) -> Option<String> {
    ["LC_ALL", name, "LANG"]
        .iter()
        .find_map(|key| std::env::var(key).ok().filter(|v| !v.is_empty()))
}

/// The language that will be used: our saved choice, else the session's.
pub fn current_language() -> String {
    let saved = xsessionrc()
        .ok()
        .and_then(|path| std::fs::read_to_string(path).ok())
        .and_then(|text| {
            let block = text.split_once(BEGIN)?.1.split_once(END)?.0;
            block
                .lines()
                .find_map(|l| l.strip_prefix("export LANG=").map(|v| v.trim_matches('\'').to_owned()))
        });
    saved.or_else(|| env_locale("LC_MESSAGES")).map(|id| normalize(&id)).unwrap_or_default()
}

pub fn current_region() -> String {
    xsessionrc()
        .ok()
        .and_then(|path| std::fs::read_to_string(path).ok())
        .and_then(|text| block_lines(&text).iter().find_map(|l| value_of(l, "LC_TIME")))
        .or_else(|| env_locale("LC_TIME"))
        .unwrap_or_default()
}

fn block_lines(text: &str) -> Vec<String> {
    text.split_once(BEGIN)
        .and_then(|(_, rest)| rest.split_once(END))
        .map(|(block, _)| block.lines().filter(|l| !l.is_empty()).map(str::to_owned).collect())
        .unwrap_or_default()
}

/// Reads `export NAME='x'` or `export NAME="${NAME:-x}"`.
fn value_of(line: &str, name: &str) -> Option<String> {
    let raw = line.strip_prefix("export ")?.strip_prefix(name)?.strip_prefix('=')?;
    let raw = raw.trim_matches(['\'', '"']);
    Some(raw.split_once(":-").map_or(raw, |(_, v)| v.trim_end_matches('}')).to_owned())
}

fn key(line: &str) -> &str {
    line.split('=').next().unwrap_or(line)
}

/// New block: `set` replaces same-named lines, `fill` only adds missing ones.
fn merge(mut lines: Vec<String>, set: Vec<String>, fill: Vec<String>) -> String {
    lines.retain(|old| !set.iter().any(|new| key(new) == key(old)));
    lines.extend(set);
    for new in fill {
        if !lines.iter().any(|old| key(old) == key(&new)) {
            lines.push(new);
        }
    }
    lines.iter().map(|l| format!("{l}\n")).collect()
}

fn save_vars(set: Vec<String>, fill: Vec<String>) -> Result<(), String> {
    let path = xsessionrc()?;
    let original = match std::fs::read_to_string(&path) {
        Ok(text) => text,
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => String::new(),
        Err(e) => return Err(format!("Could not read your session settings: {e}")),
    };
    let block = merge(block_lines(&original), set, fill);
    std::fs::write(&path, with_block(&original, &block))
        .map_err(|e| format!("Could not save your settings: {e}"))
}

fn valid(v: &str) -> bool {
    !v.is_empty() && v.chars().all(|c| c.is_ascii_alphanumeric() || "_.-@".contains(c))
}

/// Saves the regional formats for the next login, leaving the language alone.
pub fn apply_region(id: &str) -> Result<(), String> {
    if !valid(id) || !installed_ids().contains(id) {
        return Err("Support for this region is not installed.".to_owned());
    }
    let set = FORMAT_VARS.iter().map(|name| format!("export {name}='{id}'")).collect();
    save_vars(set, Vec::new())
}

/// Replaces only our block, leaving the rest of the file untouched.
fn with_block(original: &str, block: &str) -> String {
    let (before, after) = match original.split_once(BEGIN) {
        Some((before, rest)) => match rest.split_once(END) {
            Some((_, after)) => (before, after.trim_start_matches('\n')),
            None => (original, ""),
        },
        None => (original, ""),
    };
    let mut out = before.to_owned();
    if !out.is_empty() && !out.ends_with('\n') {
        out.push('\n');
    }
    out.push_str(&format!("{BEGIN}\n{block}{END}\n{after}"));
    out
}

/// Saves the display language for the next login. Regional formats are pinned
/// to their current values so they do not follow the new `LANG`.
pub fn apply_language(id: &str) -> Result<(), String> {
    if !valid(id) || !installed_ids().contains(id) {
        return Err("Support for this language is not installed.".to_owned());
    }

    let short = id.split(['.', '@']).next().unwrap_or(id);
    let base = short.split('_').next().unwrap_or(short);
    let set = vec![
        format!("export LANG='{id}'"),
        format!("export LANGUAGE='{short}:{base}'"),
    ];
    let pins = FORMAT_VARS
        .iter()
        .filter_map(|name| {
            let current = std::env::var(name).ok().or_else(|| std::env::var("LANG").ok());
            let value = current.filter(|v| valid(v))?;
            Some(format!("export {name}=\"${{{name}:-{value}}}\""))
        })
        .collect();
    save_vars(set, pins)?;
    // Display managers such as LightDM read the language from AccountsService.
    // This is best effort: the session file above is already saved.
    if let Err(error) = set_account_language(id) {
        eprintln!("aurel-settings: AccountsService language not updated: {error}");
    }
    Ok(())
}

fn set_account_language(id: &str) -> Result<(), glib::Error> {
    use glib::variant::ToVariant;

    const NAME: &str = "org.freedesktop.Accounts";
    let bus = gio::bus_get_sync(gio::BusType::System, gio::Cancellable::NONE)?;
    let call = |path: &str, interface: &str, method: &str, argument: &str| {
        bus.call_sync(
            Some(NAME),
            path,
            interface,
            method,
            Some(&(argument,).to_variant()),
            None,
            gio::DBusCallFlags::NONE,
            5_000,
            gio::Cancellable::NONE,
        )
    };
    let user = std::env::var("USER").unwrap_or_default();
    let found = call("/org/freedesktop/Accounts", NAME, "FindUserByName", &user)?;
    let path = found.child_value(0);
    let path = path.str().unwrap_or_default();
    call(path, "org.freedesktop.Accounts.User", "SetLanguage", id).map(|_| ())
}

const HELPER_FLAG: &str = "--generate-locale";
const REMOVE_FLAG: &str = "--remove-locale";

/// Asks polkit to run this program as root in locale-generation mode.
pub fn install_locale(id: &str) -> Result<(), String> {
    run_privileged(HELPER_FLAG, id)
}

pub fn remove_locale(id: &str) -> Result<(), String> {
    run_privileged(REMOVE_FLAG, id)
}

/// The locale set for the whole system, which must never be removed.
pub fn system_language() -> String {
    std::fs::read_to_string("/etc/default/locale")
        .ok()
        .and_then(|text| {
            text.lines()
                .find_map(|l| l.strip_prefix("LANG=").map(|v| normalize(v.trim_matches(['"', '\'']))))
        })
        .unwrap_or_default()
}

fn run_privileged(flag: &str, id: &str) -> Result<(), String> {
    let program = std::env::current_exe()
        .map_err(|e| format!("Could not locate Aurel Settings: {e}"))?;
    let output = Command::new("pkexec")
        .arg(program)
        .args([flag, id])
        .output()
        .map_err(|_| "pkexec is not installed, so languages cannot be changed here.".to_owned())?;
    match output.status.code() {
        Some(0) => Ok(()),
        Some(126) => Err("Authorization was cancelled.".to_owned()),
        Some(127) => Err("Authorization failed. Check that a polkit agent is running.".to_owned()),
        _ => Err(format!(
            "The operation failed. {}",
            String::from_utf8_lossy(&output.stderr).trim()
        )),
    }
}

/// Entry point for the privileged mode. Returns `None` for a normal launch.
pub fn run_locale_helper() -> Option<i32> {
    let mut args = std::env::args().skip(1);
    let flag = args.next()?;
    let action: fn(&str) -> Result<(), String> = match flag.as_str() {
        HELPER_FLAG => generate,
        REMOVE_FLAG => remove,
        _ => return None,
    };
    Some(match args.next().ok_or_else(|| "No locale given.".to_owned()).and_then(|id| action(&id)) {
        Ok(()) => 0,
        Err(error) => {
            eprintln!("{error}");
            1
        }
    })
}

/// Comments out every UTF-8 entry for `id` and regenerates. Runs as root.
fn remove(id: &str) -> Result<(), String> {
    if id == system_language() {
        return Err("This is the system language and cannot be removed.".to_owned());
    }
    let original = std::fs::read_to_string("/etc/locale.gen")
        .map_err(|e| format!("Could not read /etc/locale.gen: {e}"))?;
    let updated = disable_entries(&original, id)
        .ok_or_else(|| "This language is not managed by /etc/locale.gen.".to_owned())?;
    write_and_generate(&updated)
}

fn disable_entries(original: &str, id: &str) -> Option<String> {
    let mut found = false;
    let out = original
        .lines()
        .map(|line| {
            let mut parts = line.split_whitespace();
            let matches = matches!(
                (parts.next(), parts.next()),
                (Some(name), Some("UTF-8")) if !name.starts_with('#') && normalize(name) == id
            );
            found |= matches;
            if matches { format!("# {line}\n") } else { format!("{line}\n") }
        })
        .collect();
    found.then_some(out)
}

fn write_and_generate(content: &str) -> Result<(), String> {
    std::fs::write("/etc/locale.gen.aurel-new", content)
        .and_then(|()| std::fs::rename("/etc/locale.gen.aurel-new", "/etc/locale.gen"))
        .map_err(|e| format!("Could not update /etc/locale.gen: {e}"))?;

    let status = Command::new("/usr/sbin/locale-gen")
        .status()
        .map_err(|e| format!("Could not run locale-gen: {e}"))?;
    status.success().then_some(()).ok_or_else(|| "locale-gen failed.".to_owned())
}

/// Enables one locale in `/etc/locale.gen` and regenerates. Runs as root, so
/// only an exact entry from the system's SUPPORTED list is ever written.
fn generate(id: &str) -> Result<(), String> {
    let supported = std::fs::read_to_string("/usr/share/i18n/SUPPORTED")
        .map_err(|_| "The 'locales' package is not installed.".to_owned())?;
    let entry = supported
        .lines()
        .map(str::trim)
        .find(|line| {
            let mut parts = line.split_whitespace();
            matches!((parts.next(), parts.next()), (Some(name), Some("UTF-8")) if normalize(name) == id)
        })
        .ok_or_else(|| "Unknown locale.".to_owned())?;

    let original = std::fs::read_to_string("/etc/locale.gen")
        .map_err(|e| format!("Could not read /etc/locale.gen: {e}"))?;
    write_and_generate(&enable_entry(&original, entry))
}

fn enable_entry(original: &str, entry: &str) -> String {
    let mut found = false;
    let mut out = String::new();
    for line in original.lines() {
        if line.trim_start_matches(['#', ' ']).trim_end() == entry {
            if !found {
                out.push_str(entry);
                out.push('\n');
                found = true;
            }
        } else {
            out.push_str(line);
            out.push('\n');
        }
    }
    if !found {
        out.push_str(entry);
        out.push('\n');
    }
    out
}

/// Ends the XFCE session without a second confirmation.
pub fn log_out() -> Result<(), String> {
    let status = Command::new("xfce4-session-logout")
        .arg("--logout")
        .status()
        .map_err(|_| "Could not log out. Please log out from the Applications menu.".to_owned())?;
    status
        .success()
        .then_some(())
        .ok_or_else(|| "Could not log out. Please log out from the Applications menu.".to_owned())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_and_normalizes() {
        assert_eq!(decode("Ti<U1EBF>ng"), "Tiếng");
        assert_eq!(normalize("vi_VN.utf8"), "vi_VN.UTF-8");
        assert_eq!(normalize("ca_ES@valencia"), "ca_ES.UTF-8@valencia");
    }

    #[test]
    fn enables_only_the_requested_entry() {
        let out = enable_entry("# a UTF-8\n# vi_VN UTF-8\n", "vi_VN UTF-8");
        assert_eq!(out, "# a UTF-8\nvi_VN UTF-8\n");
        assert_eq!(enable_entry("", "vi_VN UTF-8"), "vi_VN UTF-8\n");
    }

    #[test]
    fn disables_only_the_requested_locale() {
        let out = disable_entries("vi_VN UTF-8\nen_US.UTF-8 UTF-8\n", "vi_VN.UTF-8");
        assert_eq!(out.as_deref(), Some("# vi_VN UTF-8\nen_US.UTF-8 UTF-8\n"));
        assert!(disable_entries("# vi_VN UTF-8\n", "vi_VN.UTF-8").is_none());
    }

    #[test]
    fn language_pins_keep_a_saved_region() {
        let saved = vec!["export LC_TIME='vi_VN.UTF-8'".to_owned()];
        let block = merge(saved, vec![], vec!["export LC_TIME=\"${LC_TIME:-en_US.UTF-8}\"".to_owned()]);
        assert_eq!(value_of(block.trim(), "LC_TIME").as_deref(), Some("vi_VN.UTF-8"));
    }

    #[test]
    fn block_replacement_keeps_other_lines() {
        let first = with_block("export FOO=1\n", "a\n");
        let second = with_block(&format!("{first}export BAR=2\n"), "b\n");
        assert!(second.starts_with("export FOO=1\n") && second.ends_with("export BAR=2\n"));
        assert!(second.contains("\nb\n") && !second.contains("\na\n"));
    }
}
