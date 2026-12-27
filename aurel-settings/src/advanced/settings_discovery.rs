//! Finds installed XFCE settings applications through their desktop entries.

use super::settings_app::SettingsApp;
use super::settings_launcher::find_executable;
use super::settings_metadata::{lookup, DEFAULT_ICON, HIDDEN_COMMANDS};
use gtk::glib::{KeyFile, KeyFileFlags};
use std::collections::HashSet;
use std::ffi::OsStr;
use std::path::{Path, PathBuf};

const GROUP: &str = "Desktop Entry";
const CATEGORY: &str = "X-XFCE-SettingsDialog";

/// Reads the system's desktop entries. Does file I/O: call off the UI thread.
pub fn discover() -> Vec<SettingsApp> {
    let desktop = std::env::var("XDG_CURRENT_DESKTOP").unwrap_or_default();
    let path = std::env::var_os("PATH").unwrap_or_default();
    discover_in(&application_dirs(), &desktop, &path)
}

/// XDG application directories, highest priority first.
fn application_dirs() -> Vec<PathBuf> {
    let data_home = std::env::var_os("XDG_DATA_HOME")
        .filter(|value| !value.is_empty())
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|home| Path::new(&home).join(".local/share")));
    let data_dirs = std::env::var_os("XDG_DATA_DIRS")
        .filter(|value| !value.is_empty())
        .unwrap_or_else(|| "/usr/local/share:/usr/share".into());
    data_home
        .into_iter()
        .chain(std::env::split_paths(&data_dirs))
        .filter(|dir| dir.is_absolute())
        .map(|dir| dir.join("applications"))
        .collect()
}

fn discover_in(dirs: &[PathBuf], desktop: &str, path: &OsStr) -> Vec<SettingsApp> {
    let mut seen_files = HashSet::new();
    let mut seen_commands = HashSet::new();
    let mut apps = Vec::new();

    for dir in dirs {
        // A missing or unreadable directory only means fewer entries.
        let Ok(entries) = std::fs::read_dir(dir) else {
            continue;
        };
        for file in entries.flatten().map(|entry| entry.path()) {
            if file.extension() != Some(OsStr::new("desktop")) {
                continue;
            }
            // The first file with a given name wins, even if it hides the entry.
            if !file.file_name().is_some_and(|name| seen_files.insert(name.to_owned())) {
                continue;
            }
            if let Some(app) = read_entry(&file, desktop, path) {
                if seen_commands.insert((app.program.clone(), app.args.clone())) {
                    apps.push(app);
                }
            }
        }
    }

    apps.sort_by_key(|app| app.name.to_lowercase());
    apps
}

fn read_entry(file: &Path, desktop: &str, path: &OsStr) -> Option<SettingsApp> {
    let entry = KeyFile::new();
    entry.load_from_file(file, KeyFileFlags::NONE).ok()?;

    let text = |key: &str| entry.string(GROUP, key).ok().map(|value| value.to_string());
    let localized = |key: &str| {
        entry
            .locale_string(GROUP, key, None)
            .ok()
            .map(|value| value.to_string())
            .filter(|value| !value.trim().is_empty())
    };
    let flag = |key: &str| entry.boolean(GROUP, key).unwrap_or(false);

    if text("Type").as_deref() != Some("Application")
        || flag("NoDisplay")
        || flag("Hidden")
        || flag("Terminal")
        || !shown_in(desktop, text("OnlyShowIn"), text("NotShowIn"))
    {
        return None;
    }

    let mut command = parse_exec(&text("Exec")?)?.into_iter();
    let program = command.next()?;
    let args: Vec<String> = command.collect();
    let binary = Path::new(&program).file_name()?.to_str()?.to_owned();
    if HIDDEN_COMMANDS.contains(&binary.as_str()) {
        return None;
    }

    let metadata = lookup(&binary);
    let is_dialog = list(text("Categories")).iter().any(|c| c == CATEGORY);
    if metadata.is_none() && !is_dialog {
        return None;
    }

    if let Some(try_exec) = text("TryExec").filter(|value| !value.is_empty()) {
        find_executable(&try_exec, path)?;
    }
    find_executable(&program, path)?;

    let mut keywords = list(localized("Keywords"));
    if let Some(metadata) = metadata {
        keywords.extend(metadata.keywords.iter().map(|k| k.to_string()));
    }
    keywords.push(binary);

    Some(SettingsApp {
        name: localized("Name")
            .or_else(|| metadata.map(|m| m.name.to_owned()))
            .or_else(|| file.file_stem()?.to_str().map(str::to_owned))?,
        description: localized("Comment")
            .or_else(|| metadata.map(|m| m.description.to_owned()))
            .unwrap_or_default(),
        icon: localized("Icon")
            .unwrap_or_else(|| metadata.map_or(DEFAULT_ICON, |m| m.icon).to_owned()),
        program,
        args,
        keywords,
    })
}

fn list(value: Option<String>) -> Vec<String> {
    value
        .unwrap_or_default()
        .split(';')
        .filter(|item| !item.is_empty())
        .map(str::to_owned)
        .collect()
}

/// Applies `OnlyShowIn` / `NotShowIn`. An unset desktop is treated as XFCE.
fn shown_in(desktop: &str, only: Option<String>, not: Option<String>) -> bool {
    let desktop = if desktop.is_empty() { "XFCE" } else { desktop };
    let current: Vec<&str> = desktop.split(':').collect();
    let listed = |items: &[String]| items.iter().any(|i| current.contains(&i.as_str()));
    if only.is_some() && !listed(&list(only.clone())) {
        return false;
    }
    !listed(&list(not))
}

/// Splits an `Exec=` value into arguments without involving a shell, following
/// the Desktop Entry quoting rules. Field codes such as `%f` are dropped.
fn parse_exec(exec: &str) -> Option<Vec<String>> {
    let mut args = Vec::new();
    let mut current: Option<String> = None;
    let mut quoted = false;
    let mut chars = exec.chars();

    while let Some(c) = chars.next() {
        match c {
            '"' => {
                quoted = !quoted;
                current.get_or_insert_with(String::new);
            }
            '\\' if quoted => current.get_or_insert_with(String::new).push(chars.next()?),
            '%' => {
                if chars.next()? == '%' {
                    current.get_or_insert_with(String::new).push('%');
                }
            }
            c if c.is_whitespace() && !quoted => args.extend(current.take()),
            c => current.get_or_insert_with(String::new).push(c),
        }
    }
    if quoted {
        return None;
    }
    args.extend(current);
    Some(args)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::os::unix::fs::PermissionsExt;

    #[test]
    fn parses_exec_lines() {
        assert_eq!(
            parse_exec("xfce4-panel --preferences %f").unwrap(),
            ["xfce4-panel", "--preferences"]
        );
        assert_eq!(
            parse_exec(r#""/opt/my tools/run" "a \"b\"" 100%%"#).unwrap(),
            ["/opt/my tools/run", r#"a "b""#, "100%"]
        );
        assert!(parse_exec(r#""unterminated"#).is_none());
    }

    #[test]
    fn respects_desktop_restrictions() {
        assert!(shown_in("XFCE", Some("XFCE;".into()), None));
        assert!(shown_in("", Some("XFCE;".into()), None));
        assert!(!shown_in("GNOME", Some("XFCE;".into()), None));
        assert!(!shown_in("XFCE", None, Some("XFCE;".into())));
    }

    #[test]
    fn lists_only_visible_installed_settings_tools() {
        let root = std::env::temp_dir().join(format!("aurel-advanced-{}", std::process::id()));
        let (user, system, bin) = (root.join("user"), root.join("system"), root.join("bin"));
        for dir in [&user, &system, &bin] {
            std::fs::create_dir_all(dir).unwrap();
        }
        let tool = bin.join("demo-settings");
        std::fs::write(&tool, "").unwrap();
        std::fs::set_permissions(&tool, std::fs::Permissions::from_mode(0o755)).unwrap();

        let write = |dir: &Path, file: &str, exec: &str, extra: &str| {
            let body = format!(
                "[Desktop Entry]\nType=Application\nName={file}\nExec={exec}\nCategories={CATEGORY};\n{extra}"
            );
            std::fs::write(dir.join(format!("{file}.desktop")), body).unwrap();
        };
        write(&system, "ok", "demo-settings", "");
        write(&system, "missing", "not-installed", "");
        write(&system, "hidden", "demo-settings --hidden", "NoDisplay=true\n");
        write(&system, "masked", "demo-settings --masked", "");
        write(&user, "masked", "demo-settings --masked", "Hidden=true\n");

        let apps = discover_in(&[user, system], "XFCE", bin.as_os_str());
        std::fs::remove_dir_all(&root).unwrap();

        let names: Vec<_> = apps.iter().map(|app| app.name.as_str()).collect();
        assert_eq!(names, ["ok"]);
    }
}
