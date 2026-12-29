//! Regional Formats subpage: pending choice, live preview, then Apply.

use crate::pages::datetime_config::{ClockFormat, Prefs, MONDAY, SATURDAY, SUNDAY};
use crate::pages::language_config;
use crate::pages::locale_lists::{Kind, LocaleLists};
use crate::pages::region_config;
use crate::widgets::dim_label;
use gtk::prelude::*;
use std::cell::{Cell, OnceCell, RefCell};
use std::rc::Rc;

pub struct RegionPage {
    root: gtk::Box,
    lists: OnceCell<Rc<LocaleLists>>,
    preview: Rc<Preview>,
    clock: gtk::ComboBoxText,
    week: gtk::ComboBoxText,
    apply: gtk::Button,
    notice: gtk::Label,
    value: gtk::Label,
    /// What is saved. The pending choice lives in `preview`.
    applied: RefCell<(String, Prefs)>,
    busy: Cell<bool>,
}

const AUTOMATIC: (&str, &str) = ("auto", "Automatic (Locale Default)");

fn clock_id(clock: Option<ClockFormat>) -> &'static str {
    match clock {
        Some(ClockFormat::Hour12) => "12",
        Some(ClockFormat::Hour24) => "24",
        None => AUTOMATIC.0,
    }
}

fn day_id(day: Option<u8>) -> &'static str {
    match day {
        Some(MONDAY) => "monday",
        Some(SUNDAY) => "sunday",
        Some(SATURDAY) => "saturday",
        _ => AUTOMATIC.0,
    }
}

/// A settings card holding a titled dropdown.
fn combo_card(root: &gtk::Box, name: &str, options: &[(&str, &str)]) -> gtk::ComboBoxText {
    let row = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    row.set_border_width(14);
    row.pack_start(&gtk::Label::new(Some(name)), false, false, 0);
    let combo = crate::widgets::combo_box();
    for (id, text) in std::iter::once(&AUTOMATIC).chain(options) {
        combo.append(Some(id), text);
    }
    crate::widgets::prevent_combo_wheel_change(&combo);
    row.pack_end(&combo, false, false, 0);
    root.pack_start(&card(&row), false, false, 0);
    combo
}

/// The preview card and what it currently shows.
struct Preview {
    grid: gtk::Grid,
    /// Selected region and whether it is installed.
    region: RefCell<(String, bool)>,
    prefs: Cell<Prefs>,
    request: Cell<u64>,
}

impl Preview {
    fn update(self: &Rc<Self>) {
        let (id, installed) = self.region.borrow().clone();
        // Only the newest preview request may update the card.
        let request = self.request.get() + 1;
        self.request.set(request);
        if !installed {
            self.show(&[("Preview", "Choose an installed region to see it.".to_owned())]);
            return;
        }
        let (preview, prefs) = (self.clone(), self.prefs.get());
        crate::widgets::spawn_async(
            move || region_config::preview(&id, prefs),
            move |rows| {
                if preview.request.get() == request {
                    preview.show(&rows);
                }
            },
        );
    }

    fn show(&self, rows: &[(&str, String)]) {
        for child in self.grid.children() {
            self.grid.remove(&child);
        }
        for (i, (name, value)) in rows.iter().enumerate() {
            self.grid.attach(&dim_label(name), 0, i as i32, 1, 1);
            let value = gtk::Label::new(Some(value));
            value.set_xalign(1.0);
            value.set_hexpand(true);
            value.set_line_wrap(true);
            self.grid.attach(&value, 1, i as i32, 1, 1);
        }
        self.grid.show_all();
    }
}

impl RegionPage {
    pub fn new(root: &gtk::Box, value: &gtk::Label) -> Rc<Self> {
        root.pack_start(
            &dim_label("Choose how dates, times, numbers and currency look. This does not change the display language."),
            false,
            false,
            0,
        );

        let grid = gtk::Grid::new();
        grid.set_row_spacing(8);
        grid.set_column_spacing(24);
        grid.set_border_width(14);
        root.pack_start(&title("Preview"), false, false, 0);
        root.pack_start(&card(&grid), false, false, 0);

        let clock = combo_card(root, "Time Format", &[("12", "12-hour"), ("24", "24-hour")]);
        let week = combo_card(
            root,
            "First Day of Week",
            &[("monday", "Monday"), ("sunday", "Sunday"), ("saturday", "Saturday")],
        );
        root.pack_start(
            &dim_label("Choosing a specific time format or first day affects Aurel Settings only, not the panel or other apps."),
            false,
            false,
            0,
        );

        let apply = gtk::Button::with_label("Apply");
        apply.style_context().add_class("suggested-action");
        apply.set_halign(gtk::Align::End);
        apply.set_sensitive(false);
        root.pack_start(&apply, false, false, 0);

        let notice = dim_label("");
        notice.set_no_show_all(true);
        root.pack_start(&notice, false, false, 0);

        let saved = Prefs::load();
        let region = language_config::normalize(&language_config::current_region());
        clock.set_active_id(Some(clock_id(saved.clock)));
        week.set_active_id(Some(day_id(saved.first_day)));
        let preview = Rc::new(Preview {
            grid,
            region: RefCell::new((region.clone(), false)),
            prefs: Cell::new(saved),
            request: Cell::new(0),
        });

        let page = Rc::new(RegionPage {
            root: root.clone(),
            lists: OnceCell::new(),
            preview,
            clock,
            week,
            apply,
            notice,
            value: value.clone(),
            applied: RefCell::new((region, saved)),
            busy: Cell::new(false),
        });

        for combo in [&page.clock, &page.week] {
            let weak = Rc::downgrade(&page);
            combo.connect_changed(move |_| {
                if let Some(page) = weak.upgrade() {
                    page.preview.prefs.set(page.chosen_prefs());
                    page.notice.hide();
                    page.changed();
                }
            });
        }
        let weak = Rc::downgrade(&page);
        page.apply.connect_clicked(move |_| {
            if let Some(page) = weak.upgrade() {
                page.apply_pending();
            }
        });

        let weak = Rc::downgrade(&page);
        let lists = LocaleLists::new(Kind::Region, root, value, move |id, installed| {
            if let Some(page) = weak.upgrade() {
                // A new choice makes the last "Saved" message out of date.
                if page.preview.region.borrow().0 != id {
                    page.notice.hide();
                }
                *page.preview.region.borrow_mut() = (id.to_owned(), installed);
                page.changed();
            }
        });
        let _ = page.lists.set(lists);
        page
    }

    pub fn open(&self) {
        // The Date & Time page saves the same time format.
        if !self.dirty() {
            let prefs = Prefs::load();
            self.applied.borrow_mut().1 = prefs;
            self.show_prefs(prefs);
        }
        if let Some(lists) = self.lists.get() {
            lists.open();
        }
    }

    /// Drops unapplied choices when the user leaves the page.
    pub fn discard(&self) {
        if !self.dirty() {
            return;
        }
        let (region, prefs) = self.applied.borrow().clone();
        self.show_prefs(prefs);
        self.notice.hide();
        if let Some(lists) = self.lists.get() {
            lists.select(&region);
        }
    }

    fn chosen_prefs(&self) -> Prefs {
        Prefs {
            clock: match self.clock.active_id().as_deref() {
                Some("12") => Some(ClockFormat::Hour12),
                Some("24") => Some(ClockFormat::Hour24),
                _ => None,
            },
            first_day: match self.week.active_id().as_deref() {
                Some("monday") => Some(MONDAY),
                Some("sunday") => Some(SUNDAY),
                Some("saturday") => Some(SATURDAY),
                _ => None,
            },
        }
    }

    fn show_prefs(&self, prefs: Prefs) {
        self.clock.set_active_id(Some(clock_id(prefs.clock)));
        self.week.set_active_id(Some(day_id(prefs.first_day)));
    }

    fn pending(&self) -> (String, Prefs) {
        (self.preview.region.borrow().0.clone(), self.preview.prefs.get())
    }

    pub fn dirty(&self) -> bool {
        *self.applied.borrow() != self.pending()
    }

    fn changed(&self) {
        self.apply.set_sensitive(self.dirty() && !self.busy.get());
        self.preview.update();
    }

    fn apply_pending(self: &Rc<Self>) {
        if !self.dirty() || self.busy.replace(true) {
            return;
        }
        let (id, prefs) = self.pending();
        let (old_id, old_prefs) = self.applied.borrow().clone();
        let (region_changed, prefs_changed) = (id != old_id, prefs != old_prefs);
        self.root.set_sensitive(false);
        self.show_notice("Saving…");

        let page = self.clone();
        crate::widgets::spawn_async(
            move || {
                let region = if region_changed { language_config::apply_region(&id) } else { Ok(()) };
                // Saved separately so a failure does not hide what did succeed.
                let saved = match &region {
                    Ok(()) if prefs_changed => prefs.save(),
                    _ => Ok(()),
                };
                (region, saved, id)
            },
            move |(region, saved, id)| {
                page.busy.set(false);
                page.root.set_sensitive(true);
                if region.is_ok() {
                    page.applied.borrow_mut().0 = id.clone();
                    page.value.set_text(&language_config::display_name(&id));
                    if saved.is_ok() {
                        page.applied.borrow_mut().1 = prefs;
                    }
                }
                let result = region.and(saved);
                let saved_region = result.is_ok() && region_changed;
                match result {
                    Ok(()) if region_changed => {
                        page.show_notice("Saved. Log out and back in to use the new formats.")
                    }
                    Ok(()) => page.show_notice("Preferences saved."),
                    Err(error) => page.show_notice(&error),
                }
                if let Some(lists) = page.lists.get() {
                    lists.select(&id);
                    // The time format alone does not need a new session.
                    if saved_region {
                        lists.ask_logout();
                    }
                }
            },
        );
    }

    fn show_notice(&self, text: &str) {
        self.notice.set_text(text);
        self.notice.show();
    }
}

fn title(text: &str) -> gtk::Label {
    let label = gtk::Label::new(Some(text));
    label.set_xalign(0.0);
    label.set_margin_top(6);
    label.style_context().add_class("row-title");
    label
}

fn card<W: IsA<gtk::Widget>>(child: &W) -> gtk::Frame {
    let frame = gtk::Frame::new(None);
    frame.set_shadow_type(gtk::ShadowType::None);
    frame.style_context().add_class("appearance-card");
    child.style_context().add_class("card-list");
    frame.add(child);
    frame
}
