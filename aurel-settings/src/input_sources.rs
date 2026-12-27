//! Input Sources and Add Input Source subpages. Both edit one pending list,
//! which only Apply writes to the system.

use crate::pages::advanced::{find_executable, launch_program};
use crate::input_config::{self, Applied, Snapshot, MAX_SOURCES};
use crate::pages::locale_lists::card;
use crate::widgets::{dim_label, infinite_scroll, spawn_async, PageHeader};
use crate::x11_keyboard::Keyboard;
use crate::xkb_registry::{Registry, Source};
use gtk::gdk;
use gtk::glib;
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::rc::Rc;

/// Rows of the layout list built at a time.
const PAGE_SIZE: usize = 40;
const DRAG_TARGET: &str = "aurel-input-source";

#[derive(Default)]
struct State {
    registry: Rc<Registry>,
    snapshot: Option<Snapshot>,
    applied: Vec<Source>,
    pending: Vec<Source>,
    /// Registry indexes matching the search, in list order.
    matches: Vec<usize>,
}

pub struct InputSources {
    /// Row that opens the Add Input Source subpage.
    pub add_row: gtk::ListBox,
    add_root: gtk::Box,
    state: RefCell<State>,
    list: gtk::ListBox,
    /// "Active" marks of the configured rows.
    badges: RefCell<Vec<(Source, gtk::Box)>>,
    apply: [gtk::Button; 2],
    notices: [gtk::Label; 2],
    search: gtk::SearchEntry,
    available: gtk::ListBox,
    shortcut: gtk::Label,
    header: PageHeader,
    keyboard: Option<Keyboard>,
    busy: Cell<bool>,
    loading: Cell<bool>,
}

impl InputSources {
    pub fn new(
        root: &gtk::Box,
        add_root: &gtk::Box,
        header: &PageHeader,
    ) -> Rc<Self> {
        // --- Input Sources ---
        root.pack_start(
            &dim_label("Manage the keyboard layouts and input methods available on your system."),
            false,
            false,
            0,
        );
        let notice = notice_label();
        root.pack_start(&notice, false, false, 0);
        root.pack_start(&title("Keyboard Input Sources"), false, false, 0);
        let list = gtk::ListBox::new();
        list.set_selection_mode(gtk::SelectionMode::None);
        separators(&list);
        root.pack_start(&card(&list), false, false, 0);

        let add_value = dim_label("");
        let add_row = crate::pages::language::nav_row("Add Input Source", &add_value);
        root.pack_start(&card(&add_row), false, false, 0);
        let apply = apply_button();
        root.pack_start(&apply, false, false, 0);

        root.pack_start(&title("Keyboard Switching Shortcut"), false, false, 0);
        let shortcut = gtk::Label::new(None);
        shortcut.style_context().add_class("dim-label");
        shortcut.set_line_wrap(true);
        shortcut.set_xalign(1.0);
        let shortcut_row = gtk::Box::new(gtk::Orientation::Horizontal, 12);
        shortcut_row.set_border_width(14);
        shortcut_row.pack_start(&gtk::Label::new(Some("Switch input sources")), false, false, 0);
        shortcut_row.pack_end(&shortcut, true, true, 0);
        root.pack_start(&card(&shortcut_row), false, false, 0);
        if let Some(button) = tool_button("Change in Keyboard Settings", "xfce4-keyboard-settings") {
            button.set_halign(gtk::Align::Start);
            root.pack_start(&button, false, false, 0);
        }
        input_methods(root);

        // --- Add Input Source ---
        add_root.pack_start(
            &dim_label("Choose a keyboard layout to add to your input sources."),
            false,
            false,
            0,
        );
        let add_notice = notice_label();
        add_root.pack_start(&add_notice, false, false, 0);
        // Above the list: the list must stay last to load rows while scrolling.
        let toolbar = gtk::Box::new(gtk::Orientation::Horizontal, 12);
        let search = gtk::SearchEntry::new();
        search.set_placeholder_text(Some("Search layouts, languages or countries…"));
        toolbar.pack_start(&search, true, true, 0);
        let add_apply = apply_button();
        toolbar.pack_end(&add_apply, false, false, 0);
        add_root.pack_start(&toolbar, false, false, 0);

        let available = gtk::ListBox::new();
        available.set_selection_mode(gtk::SelectionMode::None);
        // Rows are sorted by group and carry it as their widget name.
        available.set_header_func(Some(Box::new(|row, before| {
            let group = row.widget_name();
            if before.map_or(true, |b| b.widget_name() != group) {
                let heading = title(&group);
                heading.set_margin_start(10);
                heading.set_margin_bottom(4);
                heading.show();
                row.set_header(Some(&heading));
            } else {
                row.set_header(None::<&gtk::Widget>);
            }
        })));
        let empty = dim_label("No keyboard layouts to show.");
        empty.set_xalign(0.5);
        empty.set_margin_top(24);
        empty.set_margin_bottom(24);
        empty.show();
        available.set_placeholder(Some(&empty));
        add_root.pack_start(&card(&available), false, false, 0);

        let view = Rc::new(InputSources {
            add_row,
            add_root: add_root.clone(),
            state: RefCell::default(),
            list,
            badges: RefCell::default(),
            apply: [apply, add_apply],
            notices: [notice, add_notice],
            search,
            available,
            shortcut,
            header: header.clone(),
            keyboard: if input_config::is_wayland() { None } else { Keyboard::open() },
            busy: Cell::new(false),
            loading: Cell::new(false),
        });
        view.connect();
        view.reload();
        view
    }

    fn connect(self: &Rc<Self>) {
        for button in &self.apply {
            let view = self.clone();
            button.connect_clicked(move |_| view.commit());
        }
        let view = self.clone();
        self.search.connect_search_changed(move |_| view.render_available());
        self.search.connect_stop_search(|search| search.set_text(""));

        let view = self.clone();
        infinite_scroll(&self.available, move || view.append_available());
        let view = self.clone();
        self.available.connect_row_activated(move |_, row| view.toggle(row));
        let view = self.clone();
        self.available.connect_unmap(move |_| {
            let view = view.clone();
            // Do not keep hundreds of hidden rows around.
            glib::idle_add_local_once(move || {
                if !view.available.is_mapped() {
                    clear(&view.available);
                }
            });
        });

        // Clicking a configured source switches to it.
        let view = self.clone();
        self.list.connect_row_activated(move |_, row| {
            let source = usize::try_from(row.index())
                .ok()
                .and_then(|i| view.state.borrow().pending.get(i).cloned());
            let group = source.and_then(|s| view.state.borrow().applied.iter().position(|a| *a == s));
            if let (Some(keyboard), Some(group)) = (view.keyboard, group) {
                if view.in_sync() {
                    keyboard.activate(group);
                }
            }
        });
        if let Some(keyboard) = self.keyboard {
            let view = self.clone();
            keyboard.watch(move || view.update_active());
        }
        // Layouts changed by another program.
        if let Some(keymap) = gdk::Display::default().and_then(|d| gdk::Keymap::for_display(&d)) {
            let view = self.clone();
            keymap.connect_keys_changed(move |_| {
                if view.list.is_mapped() || view.available.is_mapped() {
                    view.reload();
                }
            });
        }
    }

    pub fn dirty(&self) -> bool {
        let state = self.state.borrow();
        state.pending != state.applied
    }

    /// Drops unapplied changes when the user leaves the page.
    pub fn discard(self: &Rc<Self>) {
        if self.busy.get() || !self.dirty() {
            return;
        }
        {
            let mut state = self.state.borrow_mut();
            state.pending = state.applied.clone();
        }
        self.notify("");
        self.render();
    }

    pub fn open_add(self: &Rc<Self>) {
        self.render_available();
    }

    /// Reads the system configuration off the UI thread.
    pub fn reload(self: &Rc<Self>) {
        if self.busy.get() || self.loading.replace(true) {
            return;
        }
        let need_registry = self.state.borrow().registry.layouts.is_empty();
        let view = self.clone();
        spawn_async(
            move || (need_registry.then(Registry::load), input_config::read()),
            move |(registry, snapshot)| {
                view.loading.set(false);
                if let Some(registry) = registry {
                    view.state.borrow_mut().registry = Rc::new(registry);
                }
                match snapshot {
                    Ok(snapshot) => view.adopt(snapshot),
                    Err(error) => view.notify(&error),
                }
                view.render();
                if view.available.is_mapped() {
                    view.render_available();
                }
            },
        );
    }

    fn adopt(&self, snapshot: Snapshot) {
        let dirty = self.dirty();
        let mut changed = false;
        {
            let mut state = self.state.borrow_mut();
            if !dirty {
                state.pending = snapshot.sources.clone();
            } else if state.applied != snapshot.sources {
                changed = true;
            }
            state.applied = snapshot.sources.clone();
        }
        if let Some(reason) = &snapshot.read_only {
            self.notify(reason);
        } else if changed {
            self.notify("The keyboard settings were changed elsewhere. Apply replaces them with your list.");
        } else if snapshot.server.as_ref().is_some_and(|s| *s != snapshot.sources) {
            self.notify("The running session uses different layouts than the saved settings.");
        }
        self.state.borrow_mut().snapshot = Some(snapshot);
    }

    /// True when XKB group numbers correspond to the applied list.
    fn in_sync(&self) -> bool {
        let state = self.state.borrow();
        state
            .snapshot
            .as_ref()
            .is_some_and(|s| s.server.as_ref() == Some(&state.applied))
    }

    fn active_source(&self) -> Option<Source> {
        if !self.in_sync() {
            return None;
        }
        let group = self.keyboard?.active()?;
        self.state.borrow().applied.get(group).cloned()
    }

    fn update_active(&self) {
        let active = self.active_source();
        for (source, badge) in self.badges.borrow().iter() {
            badge.set_visible(active.as_ref() == Some(source));
        }
    }

    fn writable(&self) -> bool {
        self.state
            .borrow()
            .snapshot
            .as_ref()
            .is_some_and(|s| s.read_only.is_none())
    }

    fn update_apply(&self) {
        let enabled = self.dirty() && self.writable() && !self.busy.get();
        for button in &self.apply {
            button.set_sensitive(enabled);
            button.set_label(if self.busy.get() { "Applying…" } else { "Apply" });
        }
    }

    fn notify(&self, text: &str) {
        for notice in &self.notices {
            notice.set_text(text);
            notice.set_visible(!text.is_empty());
        }
    }

    /// Redraws the configured list and everything derived from the state.
    fn render(self: &Rc<Self>) {
        let (registry, pending, options) = {
            let state = self.state.borrow();
            (
                state.registry.clone(),
                state.pending.clone(),
                state.snapshot.as_ref().map(|s| s.options.clone()),
            )
        };
        clear(&self.list);
        self.badges.borrow_mut().clear();
        for (index, source) in pending.iter().enumerate() {
            let row = self.source_row(&registry, source, index, pending.len());
            self.list.add(&row);
        }
        self.list.show_all();

        let shortcuts: Vec<&str> = options
            .iter()
            .flatten()
            .filter(|o| o.starts_with("grp:"))
            .map(|o| registry.option_name(o))
            .collect();
        self.shortcut.set_text(&match (options.is_some(), shortcuts.is_empty()) {
            (false, _) => "Unknown".to_owned(),
            (true, true) => "Not set".to_owned(),
            (true, false) => shortcuts.join(", "),
        });
        self.update_active();
        self.update_apply();
    }

    fn source_row(
        self: &Rc<Self>,
        registry: &Registry,
        source: &Source,
        index: usize,
        count: usize,
    ) -> gtk::ListBoxRow {
        let name = registry.name(source);
        let subtitle = registry
            .find(source)
            .map_or_else(|| "Not available on this system".to_owned(), |l| l.subtitle());
        let content = gtk::Box::new(gtk::Orientation::Horizontal, 8);
        content.set_border_width(8);

        // Only the handle starts a drag, so clicks on the row still work.
        let handle = gtk::EventBox::new();
        handle.add(&gtk::Image::from_icon_name(Some("open-menu-symbolic"), gtk::IconSize::Menu));
        handle.set_tooltip_text(Some("Drag to reorder"));
        content.pack_start(&handle, false, false, 4);
        content.pack_start(&two_lines(&name, &subtitle), true, true, 0);

        let badge = gtk::Box::new(gtk::Orientation::Horizontal, 4);
        let mark = gtk::Image::from_icon_name(Some("object-select-symbolic"), gtk::IconSize::Menu);
        let text = gtk::Label::new(Some("Active"));
        for child in [mark.upcast_ref::<gtk::Widget>(), text.upcast_ref()] {
            child.show();
            badge.pack_start(child, false, false, 0);
        }
        badge.set_no_show_all(true);
        content.pack_start(&badge, false, false, 8);
        self.badges.borrow_mut().push((source.clone(), badge));

        for (icon, label, step, enabled) in [
            ("go-up-symbolic", "Move up", -1, index > 0),
            ("go-down-symbolic", "Move down", 1, index + 1 < count),
        ] {
            let button = icon_button(icon, &format!("{label}: {name}"));
            button.set_sensitive(enabled);
            let view = self.clone();
            button.connect_clicked(move |_| {
                view.move_source(index, index.saturating_add_signed(step));
            });
            content.pack_start(&button, false, false, 0);
        }
        let remove = icon_button("user-trash-symbolic", &format!("Remove {name}"));
        remove.set_sensitive(count > 1);
        let view = self.clone();
        remove.connect_clicked(move |_| {
            let removed = {
                let mut state = view.state.borrow_mut();
                let allowed = state.pending.len() > 1 && index < state.pending.len();
                if allowed {
                    state.pending.remove(index);
                }
                allowed
            };
            if removed {
                view.render_later();
            }
        });
        content.pack_start(&remove, false, false, 0);

        let row = gtk::ListBoxRow::new();
        row.add(&content);

        let targets = [gtk::TargetEntry::new(DRAG_TARGET, gtk::TargetFlags::SAME_APP, 0)];
        handle.drag_source_set(gdk::ModifierType::BUTTON1_MASK, &targets, gdk::DragAction::MOVE);
        handle.connect_drag_data_get(move |_, _, data, _, _| {
            data.set(&data.target(), 8, &[index as u8]);
        });
        row.drag_dest_set(gtk::DestDefaults::ALL, &targets, gdk::DragAction::MOVE);
        let view = self.clone();
        row.connect_drag_data_received(move |_, _, _, _, data, _, _| {
            if let Some(&from) = data.data().first() {
                view.move_source(usize::from(from), index);
            }
        });
        row
    }

    fn move_source(self: &Rc<Self>, from: usize, to: usize) {
        {
            let mut state = self.state.borrow_mut();
            let len = state.pending.len();
            if self.busy.get() || from == to || from >= len || to >= len {
                return;
            }
            let source = state.pending.remove(from);
            state.pending.insert(to, source);
        }
        self.render_later();
    }

    /// Rebuilding destroys the widget whose signal is running, so wait.
    fn render_later(self: &Rc<Self>) {
        let view = self.clone();
        glib::idle_add_local_once(move || {
            view.notify("");
            view.render();
        });
    }

    fn render_available(self: &Rc<Self>) {
        let query = self.search.text();
        {
            let mut state = self.state.borrow_mut();
            let matches: Vec<usize> = state
                .registry
                .layouts
                .iter()
                .enumerate()
                .filter(|(_, layout)| layout.matches(&query))
                .map(|(i, _)| i)
                .collect();
            state.matches = matches;
        }
        clear(&self.available);
        self.append_available();
        self.update_apply();
    }

    fn append_available(self: &Rc<Self>) {
        let shown = self.available.children().len();
        let state = self.state.borrow();
        for &i in state.matches.iter().skip(shown).take(PAGE_SIZE) {
            let layout = &state.registry.layouts[i];
            let content = gtk::Box::new(gtk::Orientation::Horizontal, 12);
            content.set_border_width(10);
            content.pack_start(&two_lines(&layout.name, &layout.subtitle()), true, true, 0);
            let status = gtk::Label::new(None);
            content.pack_end(&status, false, false, 0);
            let row = gtk::ListBoxRow::new();
            row.set_widget_name(&layout.group);
            row.add(&content);
            set_status(&row, &status, &state, &layout.source);
            self.available.add(&row);
            row.show_all();
        }
    }

    /// Adds or removes the clicked layout from the pending list.
    fn toggle(self: &Rc<Self>, row: &gtk::ListBoxRow) {
        if self.busy.get() {
            return;
        }
        let mut full = false;
        {
            let mut state = self.state.borrow_mut();
            let source = usize::try_from(row.index())
                .ok()
                .and_then(|i| state.matches.get(i))
                .map(|&i| state.registry.layouts[i].source.clone());
            let Some(source) = source else {
                return;
            };
            match state.pending.iter().position(|s| *s == source) {
                // Configured sources are removed on the Input Sources page.
                Some(_) if state.applied.contains(&source) => {}
                Some(position) => {
                    state.pending.remove(position);
                }
                None if state.pending.len() >= MAX_SOURCES => full = true,
                None => state.pending.push(source.clone()),
            }
            // The status label was packed last.
            let status = row
                .child()
                .and_then(|c| c.downcast::<gtk::Box>().ok())
                .and_then(|b| b.children().pop())
                .and_then(|w| w.downcast::<gtk::Label>().ok());
            if let Some(status) = status {
                set_status(row, &status, &state, &source);
            }
        }
        self.notify(if full {
            "The keyboard system supports up to four input sources. Remove one first."
        } else {
            ""
        });
        self.render();
    }

    fn commit(self: &Rc<Self>) {
        if !self.dirty() || !self.writable() || self.busy.replace(true) {
            return;
        }
        let previous = self.active_source();
        let (expected, wanted) = {
            let state = self.state.borrow();
            (state.applied.clone(), state.pending.clone())
        };
        self.list.set_sensitive(false);
        self.available.set_sensitive(false);
        self.notify("Applying…");
        self.update_apply();

        let view = self.clone();
        spawn_async(
            move || (input_config::apply(&expected, &wanted), wanted),
            move |(result, wanted)| {
                view.busy.set(false);
                view.list.set_sensitive(true);
                view.available.set_sensitive(true);
                match result {
                    Ok(applied) => {
                        let live = matches!(applied, Applied::Live);
                        {
                            let mut state = view.state.borrow_mut();
                            state.applied = wanted.clone();
                            state.pending = wanted.clone();
                            if let Some(snapshot) = state.snapshot.as_mut() {
                                snapshot.sources = wanted.clone();
                                snapshot.server = live.then(|| wanted.clone());
                            }
                        }
                        // Keep the same source active; if it was removed, use the first.
                        if let (true, Some(keyboard)) = (live, view.keyboard) {
                            let group = previous
                                .and_then(|p| wanted.iter().position(|s| *s == p))
                                .unwrap_or(0);
                            keyboard.activate(group);
                        }
                        view.notify(if live {
                            "Input sources updated."
                        } else {
                            "Saved, but the session has not loaded the new layouts. Log out and back in."
                        });
                        if view.add_root.is_mapped() {
                            view.header.back_from_subpage();
                        }
                    }
                    Err(error) => view.notify(&error),
                }
                view.render();
                view.reload();
            },
        );
    }
}

/// Shows whether a layout is configured, selected to be added, or neither.
fn set_status(row: &gtk::ListBoxRow, status: &gtk::Label, state: &State, source: &Source) {
    let pending = state.pending.contains(source);
    let added = pending && state.applied.contains(source);
    status.set_text(match (added, pending) {
        (true, _) => "Added",
        (false, true) => "✓ Selected",
        _ => "",
    });
    row.set_activatable(!added);
}

/// IBus and Fcitx keep their own lists; only link to their settings.
fn input_methods(root: &gtk::Box) {
    let environment = ["GTK_IM_MODULE", "XMODIFIERS"]
        .iter()
        .filter_map(|name| std::env::var(name).ok())
        .collect::<String>();
    let path = std::env::var_os("PATH").unwrap_or_default();
    let mut shown = false;
    for (name, id, program, settings) in [
        ("IBus", "ibus", "ibus", "ibus-setup"),
        ("Fcitx 5", "fcitx", "fcitx5", "fcitx5-configtool"),
    ] {
        if find_executable(program, &path).is_none() {
            continue;
        }
        if !shown {
            root.pack_start(&title("Input Methods"), false, false, 0);
            shown = true;
        }
        let state = if environment.contains(id) { "In use" } else { "Installed" };
        let content = gtk::Box::new(gtk::Orientation::Horizontal, 12);
        content.set_border_width(10);
        let detail = format!("{state} · Input method framework with its own settings");
        content.pack_start(&two_lines(name, &detail), true, true, 0);
        if let Some(button) = tool_button("Settings", settings) {
            content.pack_end(&button, false, false, 0);
        }
        root.pack_start(&card(&content), false, false, 0);
    }
}

/// A button that opens an installed program, or nothing if it is missing.
fn tool_button(label: &str, program: &'static str) -> Option<gtk::Button> {
    find_executable(program, &std::env::var_os("PATH").unwrap_or_default())?;
    let button = gtk::Button::with_label(label);
    button.set_valign(gtk::Align::Center);
    button.connect_clicked(move |button| {
        let weak = button.downgrade();
        spawn_async(
            move || launch_program(program, &[]).is_ok(),
            move |opened| {
                if let (false, Some(button)) = (opened, weak.upgrade()) {
                    button.set_label("Could not open. Try again");
                }
            },
        );
    });
    Some(button)
}

fn title(text: &str) -> gtk::Label {
    let label = gtk::Label::new(Some(text));
    label.set_xalign(0.0);
    label.set_margin_top(6);
    label.style_context().add_class("row-title");
    label
}

fn two_lines(name: &str, detail: &str) -> gtk::Box {
    let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
    let name = gtk::Label::new(Some(name));
    name.set_xalign(0.0);
    name.set_line_wrap(true);
    text.pack_start(&name, false, false, 0);
    text.pack_start(&dim_label(detail), false, false, 0);
    text
}

fn notice_label() -> gtk::Label {
    let label = dim_label("");
    label.set_no_show_all(true);
    label
}

fn apply_button() -> gtk::Button {
    let button = gtk::Button::with_label("Apply");
    button.style_context().add_class("suggested-action");
    button.set_halign(gtk::Align::End);
    button.set_sensitive(false);
    button
}

fn icon_button(icon: &str, label: &str) -> gtk::Button {
    let button = gtk::Button::from_icon_name(Some(icon), gtk::IconSize::Menu);
    button.set_relief(gtk::ReliefStyle::None);
    button.set_valign(gtk::Align::Center);
    button.set_tooltip_text(Some(label));
    if let Some(accessible) = button.accessible() {
        accessible.set_property("accessible-name", label);
    }
    button
}

fn separators(list: &gtk::ListBox) {
    list.set_header_func(Some(Box::new(|row, before| {
        if before.is_some() {
            row.set_header(Some(&gtk::Separator::new(gtk::Orientation::Horizontal)));
        } else {
            row.set_header(None::<&gtk::Widget>);
        }
    })));
}

fn clear(list: &gtk::ListBox) {
    for row in list.children() {
        list.remove(&row);
    }
}
