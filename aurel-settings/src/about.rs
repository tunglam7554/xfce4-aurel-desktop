use crate::widgets::{add_boxed_list, info_row};
use gtk::prelude::*;

pub fn build(body: &gtk::Box, _page_header: crate::widgets::PageHeader) {
    let logo = os_release("LOGO").unwrap_or_else(|| "preferences-system-symbolic".into());
    let image = gtk::Image::from_icon_name(Some(&logo), gtk::IconSize::Dialog);
    image.set_pixel_size(96);
    image.set_margin_top(18);
    body.pack_start(&image, false, false, 0);

    let os_name = os_release("PRETTY_NAME").unwrap_or_else(|| "Linux".into());
    let heading = gtk::Label::new(None);
    heading.set_markup(&format!(
        "<span size='large' weight='bold'>{}</span>",
        gtk::glib::markup_escape_text(&os_name)
    ));
    heading.set_margin_bottom(6);
    body.pack_start(&heading, false, false, 0);

    add_boxed_list(
        body,
        vec![
            info_row("Application", "Aurel Settings"),
            info_row("Version", env!("CARGO_PKG_VERSION")),
            info_row("Desktop project", "Aurel Desktop"),
        ],
    );

    let mut rows: Vec<(&str, String)> = Vec::new();
    if let Some(h) = read_file("/proc/sys/kernel/hostname") {
        rows.push(("Device name", h.trim().to_string()));
    }
    rows.push(("Operating system", os_name));
    if let Some(k) = read_file("/proc/sys/kernel/osrelease") {
        rows.push(("Kernel", format!("Linux {}", k.trim())));
    }
    rows.push(("Architecture", std::env::consts::ARCH.to_string()));
    if let Ok(d) = std::env::var("XDG_CURRENT_DESKTOP") {
        let session = std::env::var("XDG_SESSION_TYPE").unwrap_or_default();
        rows.push(("Desktop", if session.is_empty() { d } else { format!("{d} ({session})") }));
    }
    rows.push(("XFCE version", xfce_version().unwrap_or_else(|| "Not detected".into())));
    rows.push((
        "GTK version",
        format!("GTK {}.{}.{}", gtk::major_version(), gtk::minor_version(), gtk::micro_version()),
    ));
    if let Some(c) = cpu() {
        rows.push(("Processor", c));
    }
    if let Some(m) = memory() {
        rows.push(("Memory", m));
    }
    if let Some(g) = gpu() {
        rows.push(("Graphics", g));
    }
    if let Some(d) = disk() {
        rows.push(("Disk (/)", d));
    }
    if let Some(u) = uptime() {
        rows.push(("Uptime", u));
    }

    add_boxed_list(body, rows.iter().map(|(t, v)| info_row(t, v)).collect());
}

fn xfce_version() -> Option<String> {
    let output = std::process::Command::new("xfce4-session")
        .arg("--version")
        .output()
        .ok()?;
    let text = if output.stdout.is_empty() {
        String::from_utf8_lossy(&output.stderr)
    } else {
        String::from_utf8_lossy(&output.stdout)
    };
    text.lines()
        .map(str::trim)
        .find(|line| !line.is_empty())
        .map(str::to_owned)
}

fn read_file(path: &str) -> Option<String> {
    std::fs::read_to_string(path).ok()
}

fn os_release(key: &str) -> Option<String> {
    let text = read_file("/etc/os-release").or_else(|| read_file("/usr/lib/os-release"))?;
    let prefix = format!("{key}=");
    text.lines()
        .find_map(|l| l.strip_prefix(prefix.as_str()))
        .map(|v| v.trim().trim_matches('"').to_string())
        .filter(|v| !v.is_empty())
}

fn cpu() -> Option<String> {
    let info = read_file("/proc/cpuinfo")?;
    let model = info
        .lines()
        .find(|l| l.starts_with("model name"))
        .and_then(|l| l.split(':').nth(1))
        .map(|s| s.trim().to_string())?;
    let threads = info.lines().filter(|l| l.starts_with("processor")).count();
    Some(format!("{model} × {threads}"))
}

fn memory() -> Option<String> {
    let info = read_file("/proc/meminfo")?;
    let kb: f64 = info
        .lines()
        .find(|l| l.starts_with("MemTotal"))?
        .split_whitespace()
        .nth(1)?
        .parse()
        .ok()?;
    Some(format!("{:.1} GiB", kb / 1024.0 / 1024.0))
}

fn gpu() -> Option<String> {
    let out = std::process::Command::new("lspci").output().ok()?;
    let text = String::from_utf8_lossy(&out.stdout);
    let names: Vec<String> = text
        .lines()
        .filter(|l| {
            l.contains("VGA compatible controller")
                || l.contains("3D controller")
                || l.contains("Display controller")
        })
        .filter_map(|l| l.splitn(2, ": ").nth(1))
        .map(|s| s.trim().to_string())
        .collect();
    if names.is_empty() { None } else { Some(names.join("\n")) }
}

fn disk() -> Option<String> {
    let out = std::process::Command::new("df").args(["-B1", "--output=size,used", "/"]).output().ok()?;
    let text = String::from_utf8_lossy(&out.stdout);
    let mut parts = text.lines().nth(1)?.split_whitespace();
    let size: f64 = parts.next()?.parse().ok()?;
    let used: f64 = parts.next()?.parse().ok()?;
    let gib = 1024f64.powi(3);
    Some(format!("{:.1} GiB used of {:.1} GiB", used / gib, size / gib))
}

fn uptime() -> Option<String> {
    let secs: f64 = read_file("/proc/uptime")?.split_whitespace().next()?.parse().ok()?;
    let s = secs as u64;
    let (d, h, m) = (s / 86400, (s % 86400) / 3600, (s % 3600) / 60);
    Some(if d > 0 {
        format!("{d}d {h}h {m}m")
    } else if h > 0 {
        format!("{h}h {m}m")
    } else {
        format!("{m}m")
    })
}
