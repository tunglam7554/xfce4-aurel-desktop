//! Power page. System access lives in the `power_*` modules.

use crate::pages::locale_lists::card;
use crate::pages::power_battery::{self, Monitor, Sample, SPAN};
use crate::pages::power_config::{self as config, Settings};
use crate::pages::power_dbus::proxy;
use crate::pages::power_profiles::{self, Profiles};
use crate::widgets::{dim_label, spawn_async, PageHeader};
use gtk::gio;
use gtk::glib;
use gtk::prelude::*;
use std::cell::{Cell, OnceCell, RefCell};
use std::rc::Rc;

/// A titled card.
struct Section {
    root: gtk::Box,
    list: gtk::ListBox,
}

/// A row with a title, an optional explanation and one control.
struct Row<W> {
    row: gtk::ListBoxRow,
    detail: gtk::Label,
    control: W,
}

struct View {
    notice: gtk::Label,
    mode: gtk::Box,
    /// One card per profile id.
    cards: Vec<(&'static str, gtk::RadioButton)>,
    battery_section: Section,
    battery: Row<gtk::Label>,
    health: Row<gtk::Label>,
    chart: gtk::DrawingArea,
    history: Rc<RefCell<Vec<Sample>>>,
    on_battery: Row<gtk::ComboBoxText>,
    on_ac: Row<gtk::ComboBoxText>,
    button: Row<gtk::ComboBoxText>,
    lid_section: Section,
    lid_battery: Row<gtk::ComboBoxText>,
    lid_ac: Row<gtk::ComboBoxText>,
    critical_section: Section,
    level: Row<gtk::SpinButton>,
    /// Counts edits of the level, to save only the last one.
    level_edit: Cell<u32>,
    level_pending: Cell<bool>,
    critical: Row<gtk::ComboBoxText>,
    notifications: Row<gtk::Switch>,
    monitor: OnceCell<Option<Monitor>>,
    profiles: OnceCell<Option<Profiles>>,
    xfconf: OnceCell<Option<gio::DBusProxy>>,
    settings: RefCell<Settings>,
    /// Set while the page itself changes a control.
    updating: Cell<bool>,
    /// Discards results of superseded reads.
    generation: Cell<u32>,
}

pub fn build(body: &gtk::Box, _header: PageHeader) {
    let notice = dim_label("");
    notice.set_no_show_all(true);
    body.pack_start(&notice, false, false, 0);

    let mode = titled(body, "Power Mode");
    let cards = profile_cards(&mode);
    let battery_section = section(body, "Battery");
    let battery = row(&battery_section, "Battery level", gtk::Label::new(None));
    let history: Rc<RefCell<Vec<Sample>>> = Rc::default();
    let chart = history_chart(&battery_section, &history);
    let health = row(&battery_section, "Battery health", gtk::Label::new(None));
    let suspend = section(body, "Automatic Suspend");
    let on_battery = row(&suspend, "On battery", crate::widgets::combo_box());
    let on_ac = row(&suspend, "When plugged in", crate::widgets::combo_box());
    let buttons = section(body, "Power Button");
    let button = row(&buttons, "When the power button is pressed", crate::widgets::combo_box());
    let lid_section = section(body, "Laptop Lid");
    let lid_battery = row(&lid_section, "On battery", crate::widgets::combo_box());
    let lid_ac = row(&lid_section, "When plugged in", crate::widgets::combo_box());
    let critical_section = section(body, "Critical Battery Level");
    let level_spin = gtk::SpinButton::with_range(1.0, 20.0, 1.0);
    crate::widgets::ignore_scroll(&level_spin);
    let level = row(&critical_section, "Critical battery percentage", level_spin);
    let critical = row(&critical_section, "Critical battery action", crate::widgets::combo_box());
    let notifications = row(&critical_section, "Power notifications", gtk::Switch::new());
    notifications.detail.set_text("Includes low battery warnings");
    notifications.detail.show();

    let view = Rc::new(View {
        notice,
        mode,
        cards,
        battery_section,
        battery,
        health,
        chart,
        history,
        on_battery,
        on_ac,
        button,
        lid_section,
        lid_battery,
        lid_ac,
        critical_section,
        level,
        level_edit: Cell::new(0),
        level_pending: Cell::new(false),
        critical,
        notifications,
        monitor: OnceCell::new(),
        profiles: OnceCell::new(),
        xfconf: OnceCell::new(),
        settings: RefCell::default(),
        updating: Cell::new(false),
        generation: Cell::new(0),
    });
    // Hidden until the system says they apply.
    for root in [&view.mode, &view.battery_section.root, &view.critical_section.root, &view.lid_section.root] {
        root.show_all();
        root.set_no_show_all(true);
        root.hide();
    }
    for combo in [
        &view.on_battery,
        &view.on_ac,
        &view.button,
        &view.critical,
        &view.lid_battery,
        &view.lid_ac,
    ] {
        combo.control.set_sensitive(false);
    }
    view.notifications.control.set_sensitive(false);
    view.health.row.set_no_show_all(true);
    view.health.row.hide();
    view.on_battery.row.set_no_show_all(true);
    view.lid_battery.row.set_no_show_all(true);
    view.level.control.set_sensitive(false);
    connect(&view);

    body.connect_map(move |_| {
        watch(&view);
        show_hardware(&view);
        reload(&view);
    });
}

fn titled(body: &gtk::Box, name: &str) -> gtk::Box {
    let root = gtk::Box::new(gtk::Orientation::Vertical, 6);
    let title = gtk::Label::new(Some(name));
    title.set_xalign(0.0);
    title.set_margin_top(12);
    title.style_context().add_class("row-title");
    root.pack_start(&title, false, false, 0);
    body.pack_start(&root, false, false, 0);
    root
}

fn section(body: &gtk::Box, name: &str) -> Section {
    let root = titled(body, name);
    let list = gtk::ListBox::new();
    list.set_selection_mode(gtk::SelectionMode::None);
    root.pack_start(&card(&list), false, false, 0);
    Section { root, list }
}

/// Square radio cards, so exactly one profile reads as selected.
fn profile_cards(root: &gtk::Box) -> Vec<(&'static str, gtk::RadioButton)> {
    let strip = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    strip.set_halign(gtk::Align::Start);
    root.pack_start(&strip, false, false, 0);
    let theme = gtk::IconTheme::default();
    let mut cards: Vec<(&'static str, gtk::RadioButton)> = Vec::new();

    for (id, name, icon, fallback) in [
        ("power-saver", "Power Saver", "power-profile-power-saver-symbolic", "battery-good-symbolic"),
        ("balanced", "Balanced", "power-profile-balanced-symbolic", "preferences-system-symbolic"),
        ("performance", "Performance", "power-profile-performance-symbolic", "utilities-system-monitor-symbolic"),
    ] {
        let button = match cards.first() {
            Some((_, first)) => gtk::RadioButton::from_widget(first),
            None => gtk::RadioButton::new(),
        };
        // Look like a button, without the round radio indicator.
        button.set_mode(false);
        button.set_size_request(120, 120);
        button.style_context().add_class("power-card");
        // Each profile has its own color in style.css.
        button.style_context().add_class(id);

        let known = theme.as_ref().is_some_and(|t| t.has_icon(icon));
        let image = gtk::Image::from_icon_name(
            Some(if known { icon } else { fallback }),
            gtk::IconSize::Dialog,
        );
        image.set_pixel_size(36);
        let content = gtk::Box::new(gtk::Orientation::Vertical, 10);
        content.set_valign(gtk::Align::Center);
        content.pack_start(&image, false, false, 0);
        content.pack_start(&gtk::Label::new(Some(name)), false, false, 0);
        button.add(&content);
        strip.pack_start(&button, false, false, 0);
        cards.push((id, button));
    }
    cards
}

/// A row charting the charge level over the last day.
fn history_chart(section: &Section, history: &Rc<RefCell<Vec<Sample>>>) -> gtk::DrawingArea {
    let content = gtk::Box::new(gtk::Orientation::Vertical, 6);
    content.set_border_width(10);
    let title = gtk::Label::new(Some("Last 24 hours"));
    title.set_xalign(0.0);
    content.pack_start(&title, false, false, 0);
    let chart = gtk::DrawingArea::new();
    chart.set_size_request(-1, 150);
    content.pack_start(&chart, false, false, 0);
    content.pack_start(&dim_label("Green: charging · Accent color: on battery"), false, false, 0);

    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    row.add(&content);
    row.show_all();
    section.list.add(&row);

    let history = history.clone();
    chart.connect_draw(move |area, cr| {
        // A failed drawing call only leaves the chart incomplete.
        let _ = draw_history(area, cr, &history.borrow());
        glib::Propagation::Proceed
    });
    chart
}

fn draw_history(
    area: &gtk::DrawingArea,
    cr: &gtk::cairo::Context,
    samples: &[Sample],
) -> Result<(), gtk::cairo::Error> {
    let style = area.style_context();
    let text = style.color(gtk::StateFlags::NORMAL);
    let accent = style
        .lookup_color("theme_selected_bg_color")
        .unwrap_or(text);
    let (width, height) = (
        f64::from(area.allocated_width()),
        f64::from(area.allocated_height()),
    );
    // Room for the percentages on the left and the times below.
    let (left, top, bottom) = (38.0, 8.0, height - 20.0);
    let plot = width - left - 4.0;
    let ink = |alpha: f64| cr.set_source_rgba(text.red(), text.green(), text.blue(), alpha);
    let y = |percent: f64| bottom - percent.clamp(0.0, 100.0) / 100.0 * (bottom - top);

    cr.set_font_size(11.0);
    cr.set_line_width(1.0);
    for percent in [0.0, 50.0, 100.0] {
        ink(0.15);
        cr.move_to(left, y(percent));
        cr.line_to(left + plot, y(percent));
        cr.stroke()?;
        ink(0.6);
        cr.move_to(0.0, y(percent) + 4.0);
        cr.show_text(&format!("{percent:.0}%"))?;
    }
    for (position, label) in [(0.0, "24h ago"), (0.5, "12h ago"), (1.0, "Now")] {
        let extents = cr.text_extents(label)?;
        cr.move_to(left + position * (plot - extents.width()), height - 5.0);
        cr.show_text(label)?;
    }
    if samples.len() < 2 {
        cr.move_to(left + 12.0, y(75.0));
        cr.show_text("Not enough battery history yet")?;
        return Ok(());
    }

    let now = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map_or(0.0, |d| d.as_secs_f64());
    let x = |time: u32| {
        let age = (now - f64::from(time)).clamp(0.0, f64::from(SPAN));
        left + (1.0 - age / f64::from(SPAN)) * plot
    };
    cr.set_line_width(2.5);
    for pair in samples.windows(2) {
        let color = if pair[1].charging {
            (0.086, 0.72, 0.306)
        } else {
            (accent.red(), accent.green(), accent.blue())
        };
        // Soft fill under the line, then the line itself.
        cr.set_source_rgba(color.0, color.1, color.2, 0.18);
        cr.move_to(x(pair[0].time), bottom);
        cr.line_to(x(pair[0].time), y(pair[0].percent));
        cr.line_to(x(pair[1].time), y(pair[1].percent));
        cr.line_to(x(pair[1].time), bottom);
        cr.close_path();
        cr.fill()?;
        cr.set_source_rgb(color.0, color.1, color.2);
        cr.move_to(x(pair[0].time), y(pair[0].percent));
        cr.line_to(x(pair[1].time), y(pair[1].percent));
        cr.stroke()?;
    }
    Ok(())
}

/// Health and history come from a slower query than the live values.
fn refresh_details(view: &Rc<View>) {
    let view = view.clone();
    spawn_async(power_battery::details, move |details| {
        view.health.row.set_visible(details.health.is_some());
        if let Some(health) = details.health {
            view.health.control.set_text(&format!("{health:.0}%"));
        }
        *view.history.borrow_mut() = details.history;
        view.chart.queue_draw();
    });
}

fn row<W: IsA<gtk::Widget> + Clone>(section: &Section, name: &str, control: W) -> Row<W> {
    let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
    text.set_valign(gtk::Align::Center);
    let title = gtk::Label::new(Some(name));
    title.set_xalign(0.0);
    title.set_line_wrap(true);
    text.pack_start(&title, false, false, 0);
    let detail = dim_label("");
    detail.set_no_show_all(true);
    text.pack_start(&detail, false, false, 0);

    let content = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    content.set_border_width(10);
    content.pack_start(&text, true, true, 0);
    control.set_valign(gtk::Align::Center);
    content.pack_end(&control, false, false, 0);

    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    row.add(&content);
    row.show_all();
    section.list.add(&row);
    Row { row, detail, control }
}

fn set_detail<W>(row: &Row<W>, text: &str) {
    row.detail.set_text(text);
    row.detail.set_visible(!text.is_empty());
}

fn connect(view: &Rc<View>) {
    bind(view, &view.on_battery.control, "inactivity-on-battery");
    bind(view, &view.on_ac.control, "inactivity-on-ac");
    bind(view, &view.button.control, "power-button-action");
    bind(view, &view.critical.control, "critical-power-action");
    bind(view, &view.lid_battery.control, "lid-action-on-battery");
    bind(view, &view.lid_ac.control, "lid-action-on-ac");

    // The spin button changes on every step, so wait until it settles.
    let weak = Rc::downgrade(view);
    view.level.control.connect_value_changed(move |_| {
        let Some(view) = weak.upgrade() else { return };
        if view.updating.get() {
            return;
        }
        let edit = view.level_edit.get().wrapping_add(1);
        view.level_edit.set(edit);
        view.level_pending.set(true);
        glib::timeout_add_local_once(std::time::Duration::from_millis(600), move || {
            if view.level_edit.get() != edit {
                return;
            }
            view.level_pending.set(false);
            let value = view.level.control.value_as_int().to_string();
            apply(&view, move || config::set("critical-power-level", "uint", &value));
        });
    });

    for (id, button) in &view.cards {
        let id = *id;
        let weak = Rc::downgrade(view);
        button.connect_toggled(move |button| {
            let Some(view) = weak.upgrade() else { return };
            let Some(Some(profiles)) = view.profiles.get() else { return };
            // The card losing the selection also emits `toggled`.
            if view.updating.get() || !button.is_active() {
                return;
            }
            let service = profiles.service();
            apply(&view, move || power_profiles::set_active(service, id));
        });
    }

    let weak = Rc::downgrade(view);
    view.notifications.control.connect_active_notify(move |switch| {
        let Some(view) = weak.upgrade() else { return };
        if view.updating.get() {
            return;
        }
        let value = if switch.is_active() { "true" } else { "false" };
        apply(&view, move || config::set("general-notification", "bool", value));
    });
}

/// Writes a `uint` setting when the user picks another value.
fn bind(view: &Rc<View>, combo: &gtk::ComboBoxText, key: &'static str) {
    let weak = Rc::downgrade(view);
    combo.connect_changed(move |combo| {
        let Some(view) = weak.upgrade() else { return };
        let Some(id) = combo.active_id().map(|id| id.to_string()) else { return };
        // An empty id stands for "not set".
        if !view.updating.get() && !id.is_empty() {
            apply(&view, move || config::set(key, "uint", &id));
        }
    });
}

/// Runs a change in the background, then shows what the system really holds.
fn apply(view: &Rc<View>, change: impl FnOnce() -> Result<(), String> + Send + 'static) {
    view.notice.hide();
    let view = view.clone();
    spawn_async(change, move |result| {
        if let Err(error) = result {
            view.notice.set_text(&format!("Could not change the setting: {error}"));
            view.notice.show();
        }
        show_hardware(&view);
        reload(&view);
    });
}

/// Connects to the services once, on the first visit.
fn watch(view: &Rc<View>) {
    let changed = || {
        let weak = Rc::downgrade(view);
        move || {
            if let Some(view) = weak.upgrade() {
                show_hardware(&view);
            }
        }
    };
    view.monitor.get_or_init(|| {
        // Each battery change may also have added a history point.
        let weak = Rc::downgrade(view);
        Monitor::new(move || {
            if let Some(view) = weak.upgrade() {
                show_hardware(&view);
                refresh_details(&view);
            }
        })
    });
    view.profiles.get_or_init(|| Profiles::new(changed()));
    view.xfconf.get_or_init(|| {
        let xfconf = proxy(
            gio::BusType::Session,
            "org.xfce.Xfconf",
            "/org/xfce/Xfconf",
            "org.xfce.Xfconf",
        )?;
        // Keep up with changes made in XFCE's own settings.
        let weak = Rc::downgrade(view);
        xfconf.connect_local("g-signal", false, move |values| {
            let channel = values
                .get(3)
                .and_then(|v| v.get::<glib::Variant>().ok())
                .filter(|parameters| parameters.n_children() > 0)
                .map(|parameters| parameters.child_value(0));
            if channel.as_ref().and_then(|c| c.str()) == Some(config::CHANNEL) {
                if let Some(view) = weak.upgrade() {
                    reload(&view);
                }
            }
            None
        });
        Some(xfconf)
    });
}

/// Battery and profile data is cached by the proxies, so this is cheap.
fn show_hardware(view: &View) {
    view.updating.set(true);

    let battery = view.monitor.get().and_then(Option::as_ref).and_then(Monitor::battery);
    view.battery_section.root.set_visible(battery.is_some());
    view.critical_section.root.set_visible(battery.is_some());
    view.on_battery.row.set_visible(battery.is_some());
    view.lid_battery.row.set_visible(battery.is_some());
    if let Some(battery) = battery {
        view.battery.control.set_text(&format!("{:.0}%", battery.percent));
        let mut status = battery.status.to_owned();
        if let Some((seconds, suffix)) = battery.remaining {
            status = format!("{status} · {} {suffix}", duration(seconds));
        }
        set_detail(&view.battery, &status);
    }

    let profiles = view.profiles.get().and_then(Option::as_ref);
    let available = profiles.map(Profiles::available).unwrap_or_default();
    view.mode.set_visible(!available.is_empty());
    let active = profiles.and_then(Profiles::active);
    for (id, button) in &view.cards {
        // Unsupported profiles are not shown.
        button.set_visible(available.iter().any(|a| a == id));
        if active.as_deref() == Some(*id) {
            button.set_active(true);
        }
    }

    view.updating.set(false);
}

fn reload(view: &Rc<View>) {
    let generation = view.generation.get().wrapping_add(1);
    view.generation.set(generation);
    refresh_details(view);
    let view = view.clone();
    spawn_async(config::read, move |settings| {
        if view.generation.get() != generation {
            return;
        }
        *view.settings.borrow_mut() = settings;
        show_settings(&view);
    });
}

fn show_settings(view: &View) {
    view.updating.set(true);
    let settings = view.settings.borrow();
    let unavailable = "XFCE Power Manager is not running";

    for (row, key, mode) in [
        (&view.on_battery, "inactivity-on-battery", "inactivity-sleep-mode-on-battery"),
        (&view.on_ac, "inactivity-on-ac", "inactivity-sleep-mode-on-ac"),
    ] {
        let never = settings.never.unwrap_or("0");
        // Only the old default is known to be "never"; show others as unset.
        let unset = if never == "14" { never } else { "" };
        let current = settings.get(key).unwrap_or(unset);
        let options = [
            (never, "Never"),
            ("5", "5 minutes"),
            ("10", "10 minutes"),
            ("15", "15 minutes"),
            ("30", "30 minutes"),
            ("60", "1 hour"),
        ];
        let other = if current.is_empty() {
            "XFCE default".to_owned()
        } else {
            format!("{current} minutes")
        };
        fill(&row.control, &options, current, &other);
        row.control.set_sensitive(
            settings.available && settings.can_suspend && settings.never.is_some(),
        );
        set_detail(
            row,
            if !settings.available {
                unavailable
            } else if !settings.can_suspend {
                "Suspend is not supported or not permitted"
            } else if settings.never.is_none() {
                "The XFCE Power Manager version could not be read"
            } else if settings.get(mode) == Some(config::HIBERNATE) {
                "XFCE is set to hibernate instead of suspending"
            } else {
                ""
            },
        );
    }

    // XFCE takes over the key unless it is told to leave it to logind.
    let by_logind =
        !settings.available || settings.get("logind-handle-power-key") == Some("true");
    if by_logind {
        let action = match settings.logind_power_key.as_deref() {
            Some("poweroff") => "Power Off",
            Some("suspend") => "Suspend",
            Some("hibernate") => "Hibernate",
            Some("hybrid-sleep") => "Hybrid Sleep",
            Some("ignore") => "Do Nothing",
            Some(other) => other,
            None => "Unknown",
        };
        fill(&view.button.control, &[("logind", action)], "logind", action);
        set_detail(&view.button, "Managed by systemd-logind");
    } else {
        let mut options = actions(&settings);
        if settings.can_hybrid_sleep {
            options.push((config::HYBRID_SLEEP, "Hybrid Sleep"));
        }
        options.push((config::ASK, "Ask for Confirmation"));
        show_action(&view.button.control, &options, settings.get("power-button-action"));
        set_detail(&view.button, "");
    }
    view.button.control.set_sensitive(!by_logind);

    let options = actions(&settings);
    show_action(&view.critical.control, &options, settings.get("critical-power-action"));
    view.critical.control.set_sensitive(settings.available);
    let level = settings.get("critical-power-level").unwrap_or("10");
    if let Ok(percent) = level.parse::<f64>() {
        if !view.level_pending.get() {
            // Keep a higher value that was set elsewhere.
            view.level.control.set_range(1.0, percent.max(20.0));
            view.level.control.set_value(percent);
        }
    }
    view.level.control.set_sensitive(settings.available);

    view.lid_section.root.set_visible(settings.has_lid);
    let lid_by_logind =
        !settings.available || settings.get("logind-handle-lid-switch") == Some("true");
    let mut lid_options = vec![(config::LID_DISPLAY_OFF, "Switch Off Display")];
    if settings.can_suspend {
        lid_options.push((config::LID_SUSPEND, "Suspend"));
    }
    if settings.can_hibernate {
        lid_options.push((config::LID_HIBERNATE, "Hibernate"));
    }
    if settings.can_hybrid_sleep {
        lid_options.push((config::LID_HYBRID_SLEEP, "Hybrid Sleep"));
    }
    lid_options.push((config::LID_LOCK, "Lock Screen"));
    if settings.can_power_off {
        lid_options.push((config::LID_POWER_OFF, "Power Off"));
    }
    lid_options.push((config::LID_NOTHING, "Do Nothing"));
    for (row, key) in [
        (&view.lid_battery, "lid-action-on-battery"),
        (&view.lid_ac, "lid-action-on-ac"),
    ] {
        let current = settings.get(key).unwrap_or("");
        let other = if current.is_empty() { "XFCE default" } else { "Other (set in XFCE)" };
        fill(&row.control, &lid_options, current, other);
        row.control.set_sensitive(!lid_by_logind);
        set_detail(row, if lid_by_logind { "Managed by the system" } else { "" });
    }
    set_detail(&view.critical, if settings.available { "" } else { unavailable });
    view.notifications
        .control
        .set_active(settings.get("general-notification") != Some("false"));
    view.notifications.control.set_sensitive(settings.available);

    view.updating.set(false);
}

/// The actions this machine supports.
fn actions(settings: &Settings) -> Vec<(&'static str, &'static str)> {
    [
        (settings.can_suspend, config::SUSPEND, "Suspend"),
        (settings.can_hibernate, config::HIBERNATE, "Hibernate"),
        (settings.can_power_off, config::POWER_OFF, "Power Off"),
        (true, config::NOTHING, "Do Nothing"),
    ]
    .into_iter()
    .filter(|(supported, ..)| *supported)
    .map(|(_, id, name)| (id, name))
    .collect()
}

fn show_action(combo: &gtk::ComboBoxText, options: &[(&str, &str)], current: Option<&str>) {
    let other = match current {
        None => "XFCE default",
        Some(config::SUSPEND) => "Suspend (unsupported)",
        Some(config::HIBERNATE) => "Hibernate (unsupported)",
        Some(config::ASK) => "Ask for Confirmation",
        Some(config::HYBRID_SLEEP) => "Hybrid Sleep",
        Some(_) => "Other",
    };
    fill(combo, options, current.unwrap_or(""), other);
}

/// Lists `options` and selects `current`, adding it as `other` if not listed,
/// so the control always shows the real value.
fn fill(combo: &gtk::ComboBoxText, options: &[(&str, &str)], current: &str, other: &str) {
    combo.remove_all();
    for (id, name) in options {
        combo.append(Some(id), name);
    }
    if !options.iter().any(|(id, _)| *id == current) {
        combo.append(Some(current), other);
    }
    combo.set_active_id(Some(current));
}

fn duration(seconds: i64) -> String {
    let minutes = (seconds + 30) / 60;
    match (minutes / 60, minutes % 60) {
        (0, m) => format!("{m} min"),
        (h, m) => format!("{h} h {m} min"),
    }
}
