//! Installed and downloadable locales, shared by the Language and Regional
//! Formats subpages.

use crate::pages::language_config::{self, Locale};
use crate::widgets::{dim_label, infinite_scroll};
use gtk::glib;
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::rc::Rc;

/// Rows are not virtualised in GTK3, so only this many are built at a time.
const PAGE_SIZE: usize = 30;

#[derive(Clone, Copy, PartialEq)]
enum Action {
    Select,
    Install,
    Remove,
}

/// Which setting a pair of lists edits.
#[derive(Clone, Copy, PartialEq)]
pub enum Kind {
    Language,
    Region,
}

impl Kind {
    fn noun(self) -> &'static str {
        match self {
            Kind::Language => "language",
            Kind::Region => "region",
        }
    }

    fn current(self) -> String {
        match self {
            Kind::Language => language_config::current_language(),
            Kind::Region => language_config::normalize(&language_config::current_region()),
        }
    }

    fn apply(self, id: &str) -> Result<(), String> {
        match self {
            Kind::Language => language_config::apply_language(id),
            Kind::Region => language_config::apply_region(id),
        }
    }
}

/// Locales that must not be uninstalled: in use by either setting or the system.
fn in_use() -> Vec<String> {
    let mut ids = vec![
        Kind::Language.current(),
        Kind::Region.current(),
        language_config::system_language(),
    ];
    for name in ["LANG", "LC_TIME"] {
        if let Ok(value) = std::env::var(name) {
            ids.push(language_config::normalize(&value));
        }
    }
    ids
}

/// The "Installed" and "Available to Download" lists with their actions.
pub struct LocaleLists {
    kind: Kind,
    root: gtk::Box,
    installed_list: gtk::ListBox,
    available_list: gtk::ListBox,
    search: gtk::SearchEntry,
    notice: gtk::Label,
    value: gtk::Label,
    /// The checked row. Language saves it at once; for Region it stays
    /// pending until the page applies it.
    applied: RefCell<String>,
    /// Called when the selection or the installed set may have changed.
    on_change: Box<dyn Fn(&str, bool)>,
    locales: RefCell<Vec<Locale>>,
    loaded: Cell<bool>,
    busy: Cell<bool>,
}

impl LocaleLists {
    /// Appends both lists to `root`. They must stay its last widgets, because
    /// the available list loads more rows as the page is scrolled to the end.
    pub fn new(
        kind: Kind,
        root: &gtk::Box,
        value: &gtk::Label,
        on_change: impl Fn(&str, bool) + 'static,
    ) -> Rc<Self> {
        let noun = kind.noun();
        let notice = dim_label("");
        notice.set_no_show_all(true);
        root.pack_start(&notice, false, false, 0);

        let installed_list = gtk::ListBox::new();
        installed_list.set_selection_mode(gtk::SelectionMode::None);
        let heading = match kind {
            Kind::Language => "Installed Languages",
            Kind::Region => "Installed Regions",
        };
        root.pack_start(&section_title(heading), false, false, 0);
        root.pack_start(&card(&installed_list), false, false, 0);

        let search = gtk::SearchEntry::new();
        search.set_placeholder_text(Some(&format!("Search {noun}s to download…")));
        root.pack_start(&section_title("Available to Download"), false, false, 0);
        root.pack_start(&search, false, false, 0);

        let available_list = gtk::ListBox::new();
        available_list.set_selection_mode(gtk::SelectionMode::None);
        let empty = dim_label(&format!("No {noun}s match your search."));
        empty.set_xalign(0.5);
        empty.set_margin_top(24);
        empty.set_margin_bottom(24);
        empty.show();
        available_list.set_placeholder(Some(&empty));
        root.pack_start(&card(&available_list), false, false, 0);

        let view = Rc::new(LocaleLists {
            kind,
            root: root.clone(),
            installed_list,
            available_list,
            search,
            notice,
            value: value.clone(),
            applied: RefCell::new(kind.current()),
            on_change: Box::new(on_change),
            locales: RefCell::default(),
            loaded: Cell::new(false),
            busy: Cell::new(false),
        });

        let weak = Rc::downgrade(&view);
        view.search.connect_search_changed(move |_| {
            if let Some(view) = weak.upgrade() {
                clear(&view.available_list);
                view.render_available();
            }
        });
        let weak = Rc::downgrade(&view);
        infinite_scroll(&view.available_list, move || {
            if let Some(view) = weak.upgrade() {
                view.append_available(PAGE_SIZE);
            }
        });
        // Drop the extra rows after leaving the subpage, so that the next visit
        // does not rebuild every row that scrolling had loaded.
        let weak = Rc::downgrade(&view);
        view.available_list.connect_unmap(move |_| {
            let weak = weak.clone();
            // Rows must not be removed while GTK is still unmapping the list.
            glib::idle_add_local_once(move || {
                if let Some(view) = weak.upgrade() {
                    view.trim_available();
                }
            });
        });
        // Clicking anywhere on an installed row selects its radio button.
        view.installed_list.connect_row_activated(|_, row| {
            let radio = row
                .child()
                .and_then(|c| c.downcast::<gtk::Box>().ok())
                .and_then(|b| b.children().into_iter().find_map(|w| w.downcast::<gtk::RadioButton>().ok()));
            if let Some(radio) = radio {
                radio.set_active(true);
            }
        });
        view
    }

    /// Loads the list on the first visit. Later visits only refresh what is
    /// installed, since the other subpage may have changed it.
    pub fn open(self: &Rc<Self>) {
        if !self.loaded.replace(true) {
            self.load();
        } else if !self.busy.get() && !self.locales.borrow().is_empty() {
            let view = self.clone();
            crate::widgets::spawn_async(language_config::installed_ids, move |installed| {
                for locale in view.locales.borrow_mut().iter_mut() {
                    locale.installed = installed.contains(&locale.id);
                }
                view.refresh();
            });
        }
    }

    /// Checks another installed locale without saving it, and redraws the
    /// installed list so the uninstall buttons match what is in use.
    pub fn select(self: &Rc<Self>, id: &str) {
        *self.applied.borrow_mut() = id.to_owned();
        if !self.locales.borrow().is_empty() {
            self.render_installed();
        }
        self.changed();
    }

    fn refresh(self: &Rc<Self>) {
        // A pending region may have been uninstalled from the Language subpage.
        if self.kind == Kind::Region {
            let selected = self.applied.borrow().clone();
            if !self.locales.borrow().iter().any(|l| l.id == selected && l.installed) {
                *self.applied.borrow_mut() = self.kind.current();
            }
        }
        self.render_installed();
        self.render_available();
        self.changed();
    }

    fn changed(&self) {
        let id = self.applied.borrow().clone();
        let installed = self.locales.borrow().iter().any(|l| l.id == id && l.installed);
        (self.on_change)(&id, installed);
    }

    /// Reads the locale list off the UI thread.
    fn load(self: &Rc<Self>) {
        self.show_notice(&format!("Loading {}s…", self.kind.noun()));
        let view = self.clone();
        crate::widgets::spawn_async(language_config::discover, move |locales| {
            *view.locales.borrow_mut() = locales;
            view.notice.hide();
            view.refresh();
        });
    }

    fn render_installed(self: &Rc<Self>) {
        clear(&self.installed_list);
        let current = self.applied.borrow().clone();
        let protected = in_use();

        // Hidden group member, active if the current language is not listed.
        let none = gtk::RadioButton::new();
        for locale in self.locales.borrow().iter().filter(|l| l.installed) {
            let radio = gtk::RadioButton::from_widget(&none);
            radio.set_can_focus(false);
            radio.set_valign(gtk::Align::Center);
            radio.set_active(locale.id == current);
            let row = language_row(locale, &radio);

            // Locales in use cannot be uninstalled.
            if locale.id != current && !protected.contains(&locale.id) {
                let tooltip = format!("Uninstall this {}", self.kind.noun());
                let remove = icon_button("user-trash-symbolic", &tooltip);
                let (weak, id, name) = (Rc::downgrade(self), locale.id.clone(), locale.native.clone());
                remove.connect_clicked(move |button| {
                    if let Some(view) = weak.upgrade() {
                        view.confirm_remove(&name, id.clone(), button);
                    }
                });
                if let Some(content) = row.child().and_then(|c| c.downcast::<gtk::Box>().ok()) {
                    content.pack_end(&remove, false, false, 0);
                }
            }
            self.installed_list.add(&row);

            let (weak, id) = (Rc::downgrade(self), locale.id.clone());
            radio.connect_toggled(move |radio| {
                if let (true, Some(view)) = (radio.is_active(), weak.upgrade()) {
                    view.run(Action::Select, id.clone(), None);
                }
            });
        }
        self.installed_list.show_all();
    }

    /// Rebuilds the list, keeping as many rows as were already loaded.
    fn render_available(self: &Rc<Self>) {
        let count = self.available_list.children().len().max(PAGE_SIZE);
        clear(&self.available_list);
        self.append_available(count);
    }

    /// Keeps only the first batch of a hidden list. A running install keeps all
    /// rows, because one of them holds its progress bar.
    fn trim_available(&self) {
        if self.busy.get() || self.available_list.is_mapped() {
            return;
        }
        for row in self.available_list.children().iter().skip(PAGE_SIZE) {
            self.available_list.remove(row);
        }
    }

    /// Adds up to `count` more matching rows after the ones already shown.
    fn append_available(self: &Rc<Self>, count: usize) {
        let shown = self.available_list.children().len();
        let query = self.search.text().trim().to_lowercase();
        let locales = self.locales.borrow();
        let matches = locales.iter().filter(|l| {
            !l.installed
                && (l.native.to_lowercase().contains(&query) || l.english.to_lowercase().contains(&query))
        });
        for locale in matches.skip(shown).take(count) {
            let download = icon_button(
                "folder-download-symbolic",
                match self.kind {
                    Kind::Language => "Download and use this language",
                    Kind::Region => "Download this region",
                },
            );
            self.available_list.add(&language_row(locale, &download));

            let (weak, id) = (Rc::downgrade(self), locale.id.clone());
            download.connect_clicked(move |button| {
                if let Some(view) = weak.upgrade() {
                    view.run(Action::Install, id.clone(), Some(button));
                }
            });
        }
        self.available_list.show_all();
    }

    /// Selects, installs or removes a language. `button` is replaced by a
    /// progress bar while a long operation runs.
    fn run(self: &Rc<Self>, action: Action, id: String, button: Option<&gtk::Button>) {
        if (action == Action::Select && *self.applied.borrow() == id) || self.busy.replace(true) {
            return;
        }
        // Choosing a region only updates the preview.
        if self.kind == Kind::Region && action == Action::Select {
            self.busy.set(false);
            *self.applied.borrow_mut() = id;
            self.changed();
            return;
        }
        // Block the other controls; the list holding the progress bar stays lit.
        let other = if action == Action::Install { &self.installed_list } else { &self.available_list };
        other.set_sensitive(false);
        self.search.set_sensitive(false);
        let (kind, noun) = (self.kind, self.kind.noun());
        match action {
            Action::Select => self.show_notice("Saving…"),
            Action::Install => {
                self.show_notice(&format!("Installing the {noun}. This may take a few minutes…"))
            }
            Action::Remove => self.show_notice(&format!("Uninstalling the {noun}…")),
        }
        if let Some(button) = button {
            show_progress(button, if action == Action::Remove { "Uninstalling…" } else { "Installing…" });
        }

        let view = self.clone();
        let requested = id.clone();
        crate::widgets::spawn_async(
            move || {
                let result = match action {
                    Action::Select => kind.apply(&requested),
                    Action::Install => language_config::install_locale(&requested).and_then(|()| {
                        match kind {
                            Kind::Language => kind.apply(&requested),
                            Kind::Region => Ok(()),
                        }
                    }),
                    Action::Remove => language_config::remove_locale(&requested),
                };
                (result, language_config::installed_ids())
            },
            move |(result, installed)| {
                view.busy.set(false);
                view.installed_list.set_sensitive(true);
                view.available_list.set_sensitive(true);
                view.search.set_sensitive(true);
                for locale in view.locales.borrow_mut().iter_mut() {
                    locale.installed = installed.contains(&locale.id);
                }
                if result.is_ok() && action != Action::Remove && kind == Kind::Language {
                    *view.applied.borrow_mut() = id.clone();
                    view.value.set_text(&language_config::display_name(&id));
                }
                if action == Action::Select {
                    view.render_installed();
                    view.changed();
                } else {
                    view.refresh();
                }
                match result {
                    Ok(()) if action == Action::Remove => {
                        let done = match kind {
                            Kind::Language => "Language uninstalled.",
                            Kind::Region => "Region uninstalled.",
                        };
                        view.show_notice(done)
                    }
                    Ok(()) if kind == Kind::Region => {
                        view.show_notice("Region downloaded. Select it above to preview and apply it.")
                    }
                    Ok(()) => {
                        view.show_notice("Language saved. It will be used the next time you log in.");
                        view.ask_logout();
                    }
                    Err(error) => view.show_notice(&error),
                }
                // The user may have left while the operation was running.
                view.trim_available();
            },
        );
    }

    fn confirm_remove(self: &Rc<Self>, name: &str, id: String, button: &gtk::Button) {
        if self.busy.get() {
            return;
        }
        let dialog = self.question(
            &format!("Uninstall {name}?"),
            "It will be removed for all users of this computer. An administrator password is required.",
            "Uninstall",
            "destructive-action",
        );
        let (view, button) = (self.clone(), button.clone());
        dialog.connect_response(move |dialog, response| {
            dialog.close();
            if response == gtk::ResponseType::Accept {
                view.run(Action::Remove, id.clone(), Some(&button));
            }
        });
        dialog.show_all();
    }

    fn question(&self, title: &str, text: &str, accept: &str, style: &str) -> gtk::MessageDialog {
        let window = self.root.toplevel().and_then(|w| w.downcast::<gtk::Window>().ok());
        let dialog = gtk::MessageDialog::new(
            window.as_ref(),
            gtk::DialogFlags::MODAL | gtk::DialogFlags::DESTROY_WITH_PARENT,
            gtk::MessageType::Question,
            gtk::ButtonsType::None,
            title,
        );
        dialog.set_secondary_text(Some(text));
        dialog.add_button("Cancel", gtk::ResponseType::Cancel);
        dialog
            .add_button(accept, gtk::ResponseType::Accept)
            .style_context()
            .add_class(style);
        dialog.set_default_response(gtk::ResponseType::Cancel);
        dialog
    }

    fn show_notice(&self, text: &str) {
        self.notice.set_text(text);
        self.notice.show();
    }

    pub fn ask_logout(self: &Rc<Self>) {
        let dialog = self.question(
            "Log out now?",
            &format!(
                "You need to log out to use the new {}. Save your work before logging out.",
                self.kind.noun()
            ),
            "Log Out",
            "suggested-action",
        );
        let view = self.clone();
        dialog.connect_response(move |dialog, response| {
            dialog.close();
            if response == gtk::ResponseType::Accept {
                if let Err(error) = language_config::log_out() {
                    view.show_notice(&error);
                }
            }
        });
        dialog.show_all();
    }
}

fn clear(list: &gtk::ListBox) {
    for row in list.children() {
        list.remove(&row);
    }
}

fn icon_button(icon: &str, tooltip: &str) -> gtk::Button {
    let button = gtk::Button::from_icon_name(Some(icon), gtk::IconSize::Button);
    button.set_tooltip_text(Some(tooltip));
    button.set_size_request(40, 40);
    button.set_valign(gtk::Align::Center);
    button
}

/// Swaps a row's button for a pulsing bar; `locale-gen` reports no percentage.
fn show_progress(button: &gtk::Button, text: &str) {
    let Some(content) = button.parent().and_then(|p| p.downcast::<gtk::Box>().ok()) else {
        return;
    };
    let bar = gtk::ProgressBar::new();
    bar.set_text(Some(text));
    bar.set_show_text(true);
    bar.set_size_request(160, -1);
    bar.set_valign(gtk::Align::Center);
    bar.set_pulse_step(0.08);
    content.remove(button);
    content.pack_end(&bar, false, false, 0);
    bar.show();

    let weak = bar.downgrade();
    glib::timeout_add_local(std::time::Duration::from_millis(100), move || match weak.upgrade() {
        Some(bar) if bar.parent().is_some() => {
            bar.pulse();
            glib::ControlFlow::Continue
        }
        _ => glib::ControlFlow::Break,
    });
}

fn section_title(text: &str) -> gtk::Label {
    let label = gtk::Label::new(Some(text));
    label.set_xalign(0.0);
    label.set_margin_top(6);
    label.style_context().add_class("row-title");
    label
}

fn language_row<W: IsA<gtk::Widget>>(locale: &Locale, control: &W) -> gtk::ListBoxRow {
    let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
    let name = gtk::Label::new(Some(&locale.native));
    name.set_xalign(0.0);
    text.pack_start(&name, false, false, 0);
    text.pack_start(&dim_label(&locale.english), false, false, 0);
    let content = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    content.set_border_width(10);
    content.pack_start(&text, true, true, 0);
    content.pack_end(control, false, false, 0);
    let row = gtk::ListBoxRow::new();
    row.set_activatable(locale.installed);
    row.add(&content);
    row
}

pub fn card<W: IsA<gtk::Widget>>(child: &W) -> gtk::Frame {
    let frame = gtk::Frame::new(None);
    frame.set_shadow_type(gtk::ShadowType::None);
    frame.style_context().add_class("appearance-card");
    child.style_context().add_class("card-list");
    frame.add(child);
    frame
}
