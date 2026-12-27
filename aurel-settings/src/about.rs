use crate::widgets::info_row;
use gtk::prelude::*;

pub fn build(body: &gtk::Box, _page_header: crate::widgets::PageHeader) {
    let os_name = os_release("PRETTY_NAME").unwrap_or_else(|| "Linux".into());
    let hostname = read_file("/proc/sys/kernel/hostname").map(|h| h.trim().to_string());
    let logo = os_release("LOGO").unwrap_or_else(|| "preferences-system-symbolic".into());

    // Hero card
    let hero_frame = card();
    hero_frame.set_margin_top(6);
    hero_frame.set_margin_bottom(18);

    let hero = gtk::Box::new(gtk::Orientation::Vertical, 10);
    hero.set_halign(gtk::Align::Center);
    hero.set_margin_top(28);
    hero.set_margin_bottom(28);
    hero.set_margin_start(24);
    hero.set_margin_end(24);

    let image = gtk::Image::from_icon_name(Some(&logo), gtk::IconSize::Dialog);
    image.set_pixel_size(88);
    image.style_context().add_class("about-logo");
    hero.pack_start(&image, false, false, 0);

    let heading = gtk::Label::new(Some(&os_name));
    heading.set_xalign(0.5);
    heading.style_context().add_class("about-os-title");
    hero.pack_start(&heading, false, false, 0);

    let badges = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    badges.set_halign(gtk::Align::Center);
    badges.pack_start(
        &badge(&format!("Aurel Settings v{}", env!("CARGO_PKG_VERSION"))),
        false,
        false,
        0,
    );
    if let Some(ref h) = hostname {
        badges.pack_start(&badge(h), false, false, 0);
    }
    hero.pack_start(&badges, false, false, 0);

    hero_frame.add(&hero);
    body.pack_start(&hero_frame, false, false, 0);

    // Hardware section
    let mut hardware_rows: Vec<(&str, String)> = Vec::new();
    if let Some(c) = cpu() {
        hardware_rows.push(("Processor", c));
    }
    if let Some(m) = memory() {
        hardware_rows.push(("Memory", m));
    }
    if let Some(g) = gpu() {
        hardware_rows.push(("Graphics", g));
    }
    if let Some(d) = disk() {
        hardware_rows.push(("Disk (/)", d));
    }
    if !hardware_rows.is_empty() {
        section_heading(body, "Hardware");
        add_card_rows(
            body,
            hardware_rows.iter().map(|(t, v)| info_row(t, v)).collect(),
        );
    }

    // Software section
    let mut software_rows: Vec<(&str, String)> = Vec::new();
    software_rows.push(("Operating system", os_name));
    if let Ok(d) = std::env::var("XDG_CURRENT_DESKTOP") {
        let session = std::env::var("XDG_SESSION_TYPE").unwrap_or_default();
        software_rows.push((
            "Desktop",
            if session.is_empty() {
                d
            } else {
                format!("{d} ({session})")
            },
        ));
    }
    software_rows.push((
        "XFCE version",
        xfce_version().unwrap_or_else(|| "Not detected".into()),
    ));
    if let Some(k) = read_file("/proc/sys/kernel/osrelease") {
        software_rows.push(("Kernel", format!("Linux {}", k.trim())));
    }
    software_rows.push(("Architecture", std::env::consts::ARCH.to_string()));
    software_rows.push((
        "GTK version",
        format!(
            "GTK {}.{}.{}",
            gtk::major_version(),
            gtk::minor_version(),
            gtk::micro_version()
        ),
    ));
    if let Some(u) = uptime() {
        software_rows.push(("Uptime", u));
    }
    section_heading(body, "Software");
    add_card_rows(
        body,
        software_rows.iter().map(|(t, v)| info_row(t, v)).collect(),
    );

    // Application section
    section_heading(body, "Application");
    add_card_rows(
        body,
        vec![
            info_row("Application", "Aurel Settings"),
            info_row("Version", env!("CARGO_PKG_VERSION")),
            info_row("Desktop project", "Aurel Desktop"),
        ],
    );

    // Link to open About Xfce dialog
    let about_xfce_link = gtk::LinkButton::with_label("xfce4-about", "About Xfce");
    about_xfce_link.set_halign(gtk::Align::Center);
    about_xfce_link.set_margin_top(16);
    about_xfce_link.set_margin_bottom(8);
    about_xfce_link.connect_activate_link(|_| {
        let _ = std::process::Command::new("xfce4-about").spawn();
        gtk::glib::Propagation::Stop
    });
    body.pack_start(&about_xfce_link, false, false, 0);
}

fn card() -> gtk::Frame {
    let frame = gtk::Frame::new(None);
    frame.set_shadow_type(gtk::ShadowType::None);
    frame.style_context().add_class("appearance-card");
    frame
}

fn add_card_rows(parent: &gtk::Box, rows: Vec<gtk::ListBoxRow>) {
    let frame = card();
    let list = gtk::ListBox::new();
    list.set_selection_mode(gtk::SelectionMode::None);
    list.set_margin_start(4);
    list.set_margin_end(4);
    list.set_margin_top(4);
    list.set_margin_bottom(4);
    list.set_header_func(Some(Box::new(|row, before| {
        if before.is_some() {
            row.set_header(Some(&gtk::Separator::new(gtk::Orientation::Horizontal)));
        }
    })));
    for row in rows {
        list.add(&row);
    }
    frame.add(&list);
    parent.pack_start(&frame, false, false, 0);
}

fn section_heading(parent: &gtk::Box, title: &str) {
    let label = gtk::Label::new(None);
    label.set_markup(&format!("<b>{}</b>", gtk::glib::markup_escape_text(title)));
    label.set_xalign(0.0);
    label.set_margin_top(18);
    label.set_margin_bottom(6);
    parent.pack_start(&label, false, false, 0);
}

fn badge(text: &str) -> gtk::Label {
    let label = gtk::Label::new(Some(text));
    label.style_context().add_class("about-badge");
    label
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
