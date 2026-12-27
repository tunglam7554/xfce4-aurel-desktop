//! Reads and writes XFCE's keyboard layout settings. `xfsettingsd` applies the
//! `keyboard-layout` Xfconf channel to the X11 session; no root is needed.

use crate::xkb_registry::Source;
use std::process::Command;
use std::time::Duration;

/// XKB supports at most four layouts at once.
pub const MAX_SOURCES: usize = 4;

const CHANNEL: &str = "keyboard-layout";
const DISABLE: &str = "/Default/XkbDisable";
const LAYOUT: &str = "/Default/XkbLayout";
const VARIANT: &str = "/Default/XkbVariant";
const MODEL: &str = "/Default/XkbModel";
const GROUP: &str = "/Default/XkbOptions/Group";
const COMPOSE: &str = "/Default/XkbOptions/Compose";

#[derive(Clone, Default)]
struct Keymap {
    sources: Vec<Source>,
    model: String,
    options: Vec<String>,
}

pub struct Snapshot {
    /// The configured input sources, in order.
    pub sources: Vec<Source>,
    /// XKB options in effect, including the switching shortcut.
    pub options: Vec<String>,
    /// What the X server has loaded, when it can be queried.
    pub server: Option<Vec<Source>>,
    /// Why changes cannot be saved, if they cannot.
    pub read_only: Option<String>,
}

pub enum Applied {
    /// The running session uses the new layouts.
    Live,
    /// Saved, but the session has not picked them up.
    Saved,
}

pub fn is_wayland() -> bool {
    std::env::var("XDG_SESSION_TYPE").is_ok_and(|v| v == "wayland")
}

fn output(program: &str, args: &[&str]) -> Option<String> {
    let out = Command::new(program).args(args).env("LC_ALL", "C").output().ok()?;
    out.status
        .success()
        .then(|| String::from_utf8_lossy(&out.stdout).trim().to_owned())
}

fn get(property: &str) -> Option<String> {
    output("xfconf-query", &["-c", CHANNEL, "-p", property])
}

fn set(property: &str, kind: &str, value: &str) -> Result<(), String> {
    output("xfconf-query", &["-c", CHANNEL, "-p", property, "-n", "-t", kind, "-s", value])
        .map(|_| ())
        .ok_or_else(|| "Could not save the keyboard settings through Xfconf.".to_owned())
}

fn keymap(layouts: &str, variants: &str, model: &str, options: &str) -> Option<Keymap> {
    let mut variants = variants.split(',');
    let sources: Vec<Source> = layouts
        .split(',')
        .map(|layout| Source {
            layout: layout.trim().to_owned(),
            variant: variants.next().unwrap_or_default().trim().to_owned(),
        })
        .filter(|source| !source.layout.is_empty())
        .collect();
    (!sources.is_empty()).then(|| Keymap {
        sources,
        model: model.to_owned(),
        options: options.split(',').filter(|o| !o.is_empty()).map(str::to_owned).collect(),
    })
}

/// Parses `setxkbmap -query`.
fn parse_query(text: &str) -> Option<Keymap> {
    let field = |name: &str| {
        text.lines()
            .find_map(|line| line.strip_prefix(name)?.strip_prefix(':'))
            .map_or("", str::trim)
    };
    keymap(field("layout"), field("variant"), field("model"), field("options"))
}

/// Parses Debian's `/etc/default/keyboard`.
fn parse_default(text: &str) -> Option<Keymap> {
    let field = |name: &str| {
        text.lines()
            .find_map(|line| line.trim().strip_prefix(name)?.strip_prefix('='))
            .map_or("", |value| value.trim_matches(['"', '\'']))
    };
    keymap(field("XKBLAYOUT"), field("XKBVARIANT"), field("XKBMODEL"), field("XKBOPTIONS"))
}

/// The X server's keymap. On Wayland this would only describe XWayland.
fn server() -> Option<Keymap> {
    if is_wayland() {
        return None;
    }
    parse_query(&output("setxkbmap", &["-query"])?)
}

/// XFCE's own layouts, only when it is set to override the system ones.
fn saved() -> Option<Keymap> {
    if get(DISABLE)? != "false" {
        return None;
    }
    let value = |property| get(property).unwrap_or_default();
    let options = [value(GROUP), value(COMPOSE)].join(",");
    keymap(&value(LAYOUT), &value(VARIANT), &value(MODEL), &options)
}

fn system_default() -> Option<Keymap> {
    parse_default(&std::fs::read_to_string("/etc/default/keyboard").ok()?)
}

pub fn read() -> Result<Snapshot, String> {
    let server = server();
    let current = saved()
        .or_else(|| server.clone())
        .or_else(system_default)
        .ok_or_else(|| "The keyboard configuration could not be read.".to_owned())?;
    let read_only = if is_wayland() {
        Some("XFCE cannot change keyboard layouts in a Wayland session.".to_owned())
    } else if output("xfconf-query", &["-l"]).is_none() {
        Some("Xfconf is not available, so layouts cannot be changed.".to_owned())
    } else {
        None
    };
    Ok(Snapshot {
        sources: current.sources,
        options: server.as_ref().map_or(current.options, |s| s.options.clone()),
        server: server.map(|s| s.sources),
        read_only,
    })
}

fn valid(source: &Source) -> bool {
    let clean = |v: &str| v.chars().all(|c| c.is_ascii_alphanumeric() || "_-".contains(c));
    !source.layout.is_empty() && clean(&source.layout) && clean(&source.variant)
}

/// Saves `sources`, provided the configuration is still `expected`. Blocks.
pub fn apply(expected: &[Source], sources: &[Source]) -> Result<Applied, String> {
    if sources.is_empty() || sources.len() > MAX_SOURCES || !sources.iter().all(valid) {
        return Err(format!("Choose between 1 and {MAX_SOURCES} valid input sources."));
    }
    let now = read()?;
    if let Some(reason) = now.read_only {
        return Err(reason);
    }
    if now.sources != expected {
        return Err("The keyboard settings were changed elsewhere. Check them and apply again.".to_owned());
    }

    let join = |part: fn(&Source) -> &str| sources.iter().map(part).collect::<Vec<_>>().join(",");
    let mut changes = vec![
        (LAYOUT, "string", join(|s| &s.layout)),
        (VARIANT, "string", join(|s| &s.variant)),
    ];
    if saved().is_none() {
        // XFCE is taking over from the system defaults: carry over what it
        // would otherwise drop.
        if let Some(old) = server().or_else(system_default) {
            if !old.model.is_empty() {
                changes.push((MODEL, "string", old.model));
            }
            for (property, prefix) in [(GROUP, "grp:"), (COMPOSE, "compose:")] {
                let kept: Vec<&str> =
                    old.options.iter().map(String::as_str).filter(|o| o.starts_with(prefix)).collect();
                if !kept.is_empty() {
                    changes.push((property, "string", kept.join(",")));
                }
            }
        }
        // Last, so that the other values are in place when it takes effect.
        changes.push((DISABLE, "bool", "false".to_owned()));
    }

    let before: Vec<Option<String>> = changes.iter().map(|(p, _, _)| get(p)).collect();
    let result = changes.iter().try_for_each(|(p, kind, value)| set(p, kind, value));
    if let Err(error) = result {
        // Restore the previous values.
        for ((property, kind, _), old) in changes.iter().zip(before) {
            let _ = match old {
                Some(value) => set(property, kind, &value).is_ok(),
                None => output("xfconf-query", &["-c", CHANNEL, "-p", property, "-r"]).is_some(),
            };
        }
        return Err(error);
    }
    if saved().map(|k| k.sources).as_deref() != Some(sources) {
        return Err("Xfconf did not keep the new settings.".to_owned());
    }
    for _ in 0..20 {
        if server().is_some_and(|k| k.sources == sources) {
            return Ok(Applied::Live);
        }
        std::thread::sleep(Duration::from_millis(150));
    }
    Ok(Applied::Saved)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_query_and_default_file() {
        let query = "rules:      evdev\nmodel:      pc105\nlayout:     us,vn\nvariant:    intl,\noptions:    grp:alt_shift_toggle\n";
        let keymap = parse_query(query).unwrap();
        assert_eq!(keymap.sources[0].variant, "intl");
        assert_eq!(keymap.sources[1].layout, "vn");
        assert_eq!(keymap.options, ["grp:alt_shift_toggle"]);
        let file = "XKBMODEL=\"pc105\"\nXKBLAYOUT=\"us\"\nXKBVARIANT=\"\"\n";
        assert_eq!(parse_default(file).unwrap().sources.len(), 1);
    }
}
