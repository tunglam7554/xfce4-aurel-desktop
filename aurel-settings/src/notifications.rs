//! Notifications page. System access lives in `notifications_config`.

use crate::pages::locale_lists::card;
use crate::pages::notifications_config::{self as config, Config, Features};
use crate::widgets::{dim_label, spawn_async, PageHeader};
use gtk::gio;
use gtk::glib;
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::rc::Rc;

/// A switch row with an optional explanation below its title.
struct Toggle {
    row: gtk::ListBoxRow,
    detail: gtk::Label,
    switch: gtk::Switch,
}

/// One entry of the application list.
struct AppRow {
    id: String,
    row: gtk::ListBoxRow,
    status: gtk::Label,
    switch: gtk::Switch,
}

struct View {
    header: PageHeader,
    stack: gtk::Stack,
    notice: gtk::Label,
    retry: gtk::Button,
    content: gtk::Box,
    dnd: Toggle,
    history: Toggle,
    position_row: gtk::ListBoxRow,
    position: gtk::ComboBoxText,
    apps_list: gtk::ListBox,
    apps_card: gtk::Frame,
    apps_empty: gtk::Label,
    apps: RefCell<Vec<AppRow>>,
    // Application subpage
    app_icon: gtk::Image,
    app_name: gtk::Label,
    allow: Toggle,
    urgent: Toggle,
    in_history: Toggle,
    history_hint: gtk::Label,
    selected: RefCell<Option<String>>,
    config: Cell<Option<Config>>,
    features: Cell<Option<Features>>,
    /// Set while the page itself changes a control.
    updating: Cell<bool>,
    /// Discards results of superseded service checks.
    generation: Cell<u32>,
    /// Coalesces bursts of configuration changes into one refresh.
    queued: Cell<bool>,
}

pub fn build(body: &gtk::Box, header: PageHeader) {
    let stack = gtk::Stack::new();
    stack.set_transition_type(gtk::StackTransitionType::SlideLeftRight);
    stack.set_transition_duration(180);
    stack.set_vhomogeneous(false);
    let main = gtk::Box::new(gtk::Orientation::Vertical, 6);
    let sub = gtk::Box::new(gtk::Orientation::Vertical, 12);
    stack.add_named(&main, "main");
    stack.add_named(&sub, "application");
    body.pack_start(&stack, true, true, 0);

    // --- Overview ---
    let notice = dim_label("");
    notice.set_no_show_all(true);
    main.pack_start(&notice, false, false, 0);
    let retry = gtk::Button::with_label("Try Again");
    retry.set_halign(gtk::Align::Start);
    retry.set_no_show_all(true);
    main.pack_start(&retry, false, false, 0);
    let content = gtk::Box::new(gtk::Orientation::Vertical, 6);
    main.pack_start(&content, false, false, 0);

    let general = section(&content, "General");
    let dnd = toggle(&general, "Do Not Disturb");
    let history = toggle(&general, "Keep notification history");
    set_detail(&history, "Record notifications that arrive during Do Not Disturb");
    let position = crate::widgets::combo_box();
    position.set_valign(gtk::Align::Center);
    let position_row = gtk::ListBoxRow::new();
    position_row.set_activatable(false);
    let line = row_box();
    line.pack_start(&title_label("Popup position"), true, true, 0);
    line.pack_end(&position, false, false, 0);
    position_row.add(&line);
    general.add(&position_row);

    heading(&content, "Applications");
    let apps_list = gtk::ListBox::new();
    apps_list.set_selection_mode(gtk::SelectionMode::None);
    let apps_card = card(&apps_list);
    apps_card.set_no_show_all(true);
    content.pack_start(&apps_card, false, false, 0);
    let apps_empty = dim_label(
        "No applications yet. An application appears here after it sends its first notification.",
    );
    apps_empty.set_no_show_all(true);
    content.pack_start(&apps_empty, false, false, 0);

    // --- Application subpage ---
    let identity = gtk::Box::new(gtk::Orientation::Horizontal, 14);
    let app_icon = gtk::Image::new();
    let app_name = gtk::Label::new(None);
    app_name.set_xalign(0.0);
    app_name.set_line_wrap(true);
    app_name.style_context().add_class("user-display-name");
    identity.pack_start(&app_icon, false, false, 0);
    identity.pack_start(&app_name, true, true, 0);
    sub.pack_start(&identity, false, false, 0);
    let preferences = section(&sub, "Notification Preferences");
    let allow = toggle(&preferences, "Allow notifications");
    set_detail(&allow, "Show popups from this application");
    let urgent = toggle(&preferences, "Allow urgent notifications");
    set_detail(&urgent, "Urgent popups appear even during Do Not Disturb or when notifications are off");
    let in_history = toggle(&preferences, "Show in notification history");
    let history_hint = dim_label(
        "To choose whether this application is recorded, turn on “Keep notification history”.",
    );
    history_hint.set_no_show_all(true);
    sub.pack_start(&history_hint, false, false, 0);

    let view = Rc::new(View {
        header,
        stack: stack.clone(),
        notice,
        retry,
        content,
        dnd,
        history,
        position_row,
        position,
        apps_list,
        apps_card,
        apps_empty,
        apps: RefCell::default(),
        app_icon,
        app_name,
        allow,
        urgent,
        in_history,
        history_hint,
        selected: RefCell::default(),
        config: Cell::new(None),
        features: Cell::new(None),
        updating: Cell::new(false),
        generation: Cell::new(0),
        queued: Cell::new(false),
    });
    // Hidden until the service is known to be there.
    view.content.show_all();
    view.content.set_no_show_all(true);
    view.content.hide();
    connect(&view);

    body.connect_map(move |_| check_service(&view));
}

fn connect(view: &Rc<View>) {
    {
        let view_ref = view.clone();
        view.retry.connect_clicked(move |_| check_service(&view_ref));
    }
    on_toggle(view, &view.dnd.switch, |_, config, on| {
        config.set_flag(config::DO_NOT_DISTURB, on)
    });
    on_toggle(view, &view.history.switch, |_, config, on| {
        config.set_flag(config::HISTORY, on)
    });
    on_toggle(view, &view.allow.switch, |view, config, on| {
        on_selected(view, |app| config.set_listed(config::MUTED, app, !on))
    });
    on_toggle(view, &view.urgent.switch, |view, config, on| {
        on_selected(view, |app| config.set_listed(config::DENIED_URGENT, app, !on))
    });
    on_toggle(view, &view.in_history.switch, |view, config, on| {
        on_selected(view, |app| config.set_listed(config::EXCLUDED_FROM_HISTORY, app, !on))
    });
    {
        let view_ref = view.clone();
        view.position.connect_changed(move |combo| {
            let (Some(config), Some(features), Some(index)) =
                (view_ref.config.get(), view_ref.features.get(), combo.active())
            else {
                return;
            };
            if !view_ref.updating.get() {
                finish(&view_ref, config.set_position(features, index as usize));
            }
        });
    }
    {
        let view_ref = view.clone();
        view.apps_list.connect_row_activated(move |_, row| {
            let id = view_ref
                .apps
                .borrow()
                .iter()
                .find(|app| &app.row == row)
                .map(|app| app.id.clone());
            if let Some(id) = id {
                open_application(&view_ref, id);
            }
        });
    }
}

fn on_selected(
    view: &View,
    write: impl FnOnce(&str) -> Result<(), String>,
) -> Result<(), String> {
    view.selected.borrow().as_deref().map_or(Ok(()), write)
}

/// Saves a user's change of `switch`; changes made by the page are ignored.
fn on_toggle(
    view: &Rc<View>,
    switch: &gtk::Switch,
    save: impl Fn(&View, Config, bool) -> Result<(), String> + 'static,
) {
    let view = view.clone();
    switch.connect_active_notify(move |switch| {
        if view.updating.get() {
            return;
        }
        if let Some(config) = view.config.get() {
            let result = save(&view, config, switch.is_active());
            finish(&view, result);
        }
    });
}

/// Reports a failed save and puts the controls back to what is really stored.
fn finish(view: &Rc<View>, result: Result<(), String>) {
    match result {
        Ok(()) => view.notice.hide(),
        Err(error) => show_notice(view, &error),
    }
    queue_refresh(view);
}

fn show_notice(view: &View, text: &str) {
    view.notice.set_text(text);
    view.notice.show();
}

/// The service can be installed, replaced or stopped while the app runs.
fn check_service(view: &Rc<View>) {
    let generation = view.generation.get().wrapping_add(1);
    view.generation.set(generation);
    view.retry.set_sensitive(false);
    let view = view.clone();
    spawn_async(config::detect, move |detected| {
        if view.generation.get() != generation {
            return;
        }
        view.retry.set_sensitive(true);
        let opened = detected.and_then(|features| {
            let config = match view.config.get() {
                Some(config) => config,
                None => {
                    let config = Config::open()?;
                    view.config.set(Some(config));
                    let view = view.clone();
                    config.watch(move || queue_refresh(&view));
                    config
                }
            };
            Ok((features, config))
        });
        match opened {
            Ok((features, _)) => {
                view.features.set(Some(features));
                view.notice.hide();
                view.retry.hide();
                view.content.show();
                fill_positions(&view, features);
                refresh(&view);
            }
            Err(error) => {
                view.features.set(None);
                while view.header.back_from_subpage() {}
                view.content.hide();
                show_notice(&view, &error);
                view.retry.show();
            }
        }
    });
}

fn fill_positions(view: &View, features: Features) {
    view.updating.set(true);
    view.position.remove_all();
    for (_, label) in features.positions() {
        view.position.append_text(label);
    }
    view.updating.set(false);
}

fn queue_refresh(view: &Rc<View>) {
    if view.queued.replace(true) {
        return;
    }
    let view = view.clone();
    glib::idle_add_local_once(move || {
        view.queued.set(false);
        refresh(&view);
    });
}

/// Puts every control in step with the stored settings.
fn refresh(view: &Rc<View>) {
    let (Some(config), Some(features)) = (view.config.get(), view.features.get()) else {
        return;
    };
    let mut known = config.list(config::KNOWN);
    known.sort_by_cached_key(|id| display_name(id).to_lowercase());
    known.dedup();
    let changed = !view.apps.borrow().iter().map(|app| &app.id).eq(known.iter());
    if changed {
        rebuild_apps(view, config, &known);
    }

    view.updating.set(true);
    let dnd = config.flag(config::DO_NOT_DISTURB);
    let history = config.flag(config::HISTORY);
    set_toggle(&view.dnd, dnd, config.writable(config::DO_NOT_DISTURB));
    set_detail(
        &view.dnd,
        match (dnd, history) {
            (false, _) => "Off — notification popups are shown",
            (true, true) => "On — popups are hidden except urgent ones and level indicators; history is kept",
            (true, false) => "On — popups are hidden except urgent ones and level indicators; history is off",
        },
    );
    set_toggle(&view.history, history, config.writable(config::HISTORY));
    view.position
        .set_active(Some(config.position(features) as u32));
    let movable = config.writable(config::POSITION);
    view.position.set_sensitive(movable);
    view.position_row
        .set_tooltip_text((!movable).then_some("This setting is locked by the system."));

    let muted = config.list(config::MUTED);
    let denied = config.list(config::DENIED_URGENT);
    for app in view.apps.borrow().iter() {
        let allowed = !muted.contains(&app.id);
        app.switch.set_active(allowed);
        app.switch.set_sensitive(config.writable(config::MUTED));
        app.status.set_text(match (allowed, denied.contains(&app.id)) {
            (true, _) => "On",
            (false, false) if features.urgent_control => "Urgent notifications only",
            _ => "Off",
        });
    }

    if let Some(id) = view.selected.borrow().as_ref() {
        set_toggle(&view.allow, !muted.contains(id), config.writable(config::MUTED));
        view.urgent.row.set_visible(features.urgent_control);
        set_toggle(&view.urgent, !denied.contains(id), config.writable(config::DENIED_URGENT));
        let recordable = features.history_exclusion && history;
        view.in_history.row.set_visible(recordable);
        view.history_hint
            .set_visible(features.history_exclusion && !history);
        set_toggle(
            &view.in_history,
            !config.list(config::EXCLUDED_FROM_HISTORY).contains(id),
            config.writable(config::EXCLUDED_FROM_HISTORY),
        );
    }
    view.updating.set(false);
}

fn rebuild_apps(view: &Rc<View>, config: Config, known: &[String]) {
    // Release the borrow first: destroying rows emits signals.
    let old = std::mem::take(&mut *view.apps.borrow_mut());
    for app in old {
        view.apps_list.remove(&app.row);
    }
    let apps = known
        .iter()
        .map(|id| {
            let name = display_name(id);
            let row = gtk::ListBoxRow::new();
            let line = row_box();
            line.pack_start(&app_image(id, 32), false, false, 0);
            let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
            text.set_valign(gtk::Align::Center);
            let title = title_label(&name);
            title.set_ellipsize(gtk::pango::EllipsizeMode::End);
            let status = dim_label("");
            text.pack_start(&title, false, false, 0);
            text.pack_start(&status, false, false, 0);
            line.pack_start(&text, true, true, 0);
            line.pack_end(
                &gtk::Image::from_icon_name(Some("go-next-symbolic"), gtk::IconSize::Menu),
                false,
                false,
                0,
            );
            let switch = gtk::Switch::new();
            switch.set_valign(gtk::Align::Center);
            label_control(&switch, &format!("Allow notifications from {name}"));
            let app = id.clone();
            on_toggle(view, &switch, move |_, _, on| {
                config.set_listed(config::MUTED, &app, !on)
            });
            line.pack_end(&switch, false, false, 0);
            row.add(&line);
            view.apps_list.add(&row);
            row.show_all();
            AppRow {
                id: id.clone(),
                row,
                status,
                switch,
            }
        })
        .collect();
    *view.apps.borrow_mut() = apps;
    view.apps_card.set_visible(!known.is_empty());
    view.apps_list.show();
    view.apps_empty.set_visible(known.is_empty());
}

fn open_application(view: &Rc<View>, id: String) {
    let name = display_name(&id);
    set_app_image(&view.app_icon, &id, 48);
    view.app_name.set_text(&name);
    for (toggle, title) in [
        (&view.allow, "Allow notifications"),
        (&view.urgent, "Allow urgent notifications"),
        (&view.in_history, "Show in notification history"),
    ] {
        label_control(&toggle.switch, &format!("{title} from {name}"));
    }
    *view.selected.borrow_mut() = Some(id);
    refresh(view);

    let scrolled = view
        .stack
        .ancestor(gtk::ScrolledWindow::static_type())
        .and_then(|w| w.downcast::<gtk::ScrolledWindow>().ok());
    let position = scrolled.as_ref().map_or(0.0, |s| s.vadjustment().value());
    if let Some(ref s) = scrolled {
        s.vadjustment().set_value(0.0);
    }
    view.stack.set_visible_child_name("application");
    let stack = view.stack.clone();
    view.header.show_subpage(
        &name,
        Rc::new(move || {
            stack.set_visible_child_name("main");
            if let Some(ref s) = scrolled {
                s.vadjustment().set_value(position);
            }
        }),
    );
}

/// The desktop entry of an application, if `id` names one. xfce4-notifyd
/// identifies applications by desktop entry, or else by the name they sent.
fn desktop_entry(id: &str) -> Option<gio::DesktopAppInfo> {
    gio::DesktopAppInfo::new(&format!("{id}.desktop"))
}

fn display_name(id: &str) -> String {
    desktop_entry(id).map_or_else(|| id.to_owned(), |entry| entry.display_name().to_string())
}

fn set_app_image(image: &gtk::Image, id: &str, size: i32) {
    if let Some(icon) = desktop_entry(id).and_then(|entry| entry.icon()) {
        image.set_from_gicon(&icon, gtk::IconSize::Dialog);
    } else {
        let themed = gtk::IconTheme::default().is_some_and(|theme| theme.has_icon(id));
        let icon = if themed { id } else { "application-x-executable" };
        image.set_from_icon_name(Some(icon), gtk::IconSize::Dialog);
    }
    image.set_pixel_size(size);
}

fn app_image(id: &str, size: i32) -> gtk::Image {
    let image = gtk::Image::new();
    set_app_image(&image, id, size);
    image
}

/// Names a control for screen readers.
fn label_control(control: &gtk::Switch, name: &str) {
    if let Some(accessible) = control.accessible() {
        accessible.set_property("accessible-name", name);
    }
}

fn heading(body: &gtk::Box, name: &str) {
    let title = title_label(name);
    title.set_margin_top(12);
    body.pack_start(&title, false, false, 0);
}

/// A titled card.
fn section(body: &gtk::Box, name: &str) -> gtk::ListBox {
    heading(body, name);
    let list = gtk::ListBox::new();
    list.set_selection_mode(gtk::SelectionMode::None);
    body.pack_start(&card(&list), false, false, 0);
    list
}

fn title_label(text: &str) -> gtk::Label {
    let label = gtk::Label::new(Some(text));
    label.set_xalign(0.0);
    label.style_context().add_class("row-title");
    label
}

fn row_box() -> gtk::Box {
    let line = gtk::Box::new(gtk::Orientation::Horizontal, 16);
    line.set_border_width(14);
    line
}

/// A switch row. Activating the row flips the switch.
fn toggle(list: &gtk::ListBox, title: &str) -> Toggle {
    let row = gtk::ListBoxRow::new();
    let line = row_box();
    let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
    text.set_valign(gtk::Align::Center);
    text.pack_start(&title_label(title), false, false, 0);
    let detail = dim_label("");
    detail.set_no_show_all(true);
    text.pack_start(&detail, false, false, 0);
    line.pack_start(&text, true, true, 0);
    let switch = gtk::Switch::new();
    switch.set_valign(gtk::Align::Center);
    label_control(&switch, title);
    line.pack_end(&switch, false, false, 0);
    row.add(&line);
    list.add(&row);
    let target = switch.clone();
    let own_row = row.clone();
    list.connect_row_activated(move |_, activated| {
        if activated == &own_row && target.is_sensitive() {
            target.set_active(!target.is_active());
        }
    });
    Toggle { row, detail, switch }
}

fn set_detail(toggle: &Toggle, text: &str) {
    toggle.detail.set_text(text);
    toggle.detail.show();
}

fn set_toggle(toggle: &Toggle, on: bool, writable: bool) {
    toggle.switch.set_active(on);
    toggle.switch.set_sensitive(writable);
    toggle
        .row
        .set_tooltip_text((!writable).then_some("This setting is locked by the system."));
}
