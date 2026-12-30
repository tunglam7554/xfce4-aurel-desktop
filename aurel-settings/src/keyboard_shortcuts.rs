//! Dedicated Keyboard Shortcuts subpage: categorized discovery, search,
//! inline shortcut recording, conflict detection, and reset to defaults.

use crate::pages::keyboard_config::{
    self, find_conflict, format_accelerator_display, key_event_to_accelerator, KeyboardShortcut,
    ShortcutCategory,
};
use crate::pages::locale_lists::card;
use crate::widgets::dim_label;
use gtk::gdk;
use gtk::glib;
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::collections::BTreeMap;
use std::rc::Rc;

pub struct KeyboardShortcutsPage {
    root: gtk::Box,
    notice: gtk::Label,
    search: gtk::SearchEntry,
    reset_btn: gtk::Button,
    categories_box: gtk::Box,
    empty_label: gtk::Label,
    shortcuts: RefCell<Vec<KeyboardShortcut>>,
    recording_id: RefCell<Option<String>>,
    key_handler_connected: Cell<bool>,
    _watch: RefCell<Option<Box<dyn std::any::Any>>>,
}

impl KeyboardShortcutsPage {
    pub fn new(root: &gtk::Box) -> Rc<Self> {
        root.pack_start(
            &dim_label("Click a shortcut to record a new key combination. Press Esc to cancel."),
            false,
            false,
            0,
        );

        let notice = dim_label("");
        notice.set_no_show_all(true);
        root.pack_start(&notice, false, false, 0);

        let toolbar = gtk::Box::new(gtk::Orientation::Horizontal, 12);
        let search = gtk::SearchEntry::new();
        search.set_placeholder_text(Some("Search shortcuts…"));
        toolbar.pack_start(&search, true, true, 0);

        let reset_btn = gtk::Button::with_label("Reset to Defaults");
        reset_btn.set_valign(gtk::Align::Center);
        toolbar.pack_end(&reset_btn, false, false, 0);
        root.pack_start(&toolbar, false, false, 0);

        let categories_box = gtk::Box::new(gtk::Orientation::Vertical, 10);
        root.pack_start(&categories_box, false, false, 0);

        let empty_label = dim_label("No keyboard shortcuts match your search.");
        empty_label.set_xalign(0.5);
        empty_label.set_margin_top(24);
        empty_label.set_no_show_all(true);
        root.pack_start(&empty_label, false, false, 0);

        let page = Rc::new(Self {
            root: root.clone(),
            notice,
            search,
            reset_btn,
            categories_box,
            empty_label,
            shortcuts: RefCell::new(Vec::new()),
            recording_id: RefCell::new(None),
            key_handler_connected: Cell::new(false),
            _watch: RefCell::new(None),
        });

        connect_events(&page);
        let page_watch = page.clone();
        *page._watch.borrow_mut() = keyboard_config::watch_xfconf_channel(
            "xfce4-keyboard-shortcuts",
            Rc::new(move || page_watch.reload()),
        );
        page
    }

    pub fn reload(&self) {
        self.cancel_recording();
        match keyboard_config::load_shortcuts() {
            Ok(list) => {
                self.notice.hide();
                *self.shortcuts.borrow_mut() = list;
                self.rebuild_list();
            }
            Err(err) => {
                self.notice.set_text(&err);
                self.notice.show();
                self.shortcuts.borrow_mut().clear();
                self.rebuild_list();
            }
        }
    }

    pub fn cancel_recording(&self) {
        if self.recording_id.borrow_mut().take().is_some() {
            self.rebuild_list();
        }
    }

    fn rebuild_list(&self) {
        for child in self.categories_box.children() {
            self.categories_box.remove(&child);
        }

        let query = self.search.text().trim().to_lowercase();
        let shortcuts = self.shortcuts.borrow();
        let recording = self.recording_id.borrow().clone();

        let mut grouped: BTreeMap<ShortcutCategory, Vec<&KeyboardShortcut>> = BTreeMap::new();
        for s in shortcuts.iter() {
            if !query.is_empty()
                && !s.label.to_lowercase().contains(&query)
                && !s.action_value.to_lowercase().contains(&query)
                && !format_accelerator_display(&s.accelerator)
                    .to_lowercase()
                    .contains(&query)
            {
                continue;
            }
            grouped.entry(s.category).or_default().push(s);
        }

        if grouped.is_empty() {
            self.empty_label.show();
            self.categories_box.show_all();
            return;
        }
        self.empty_label.hide();

        for (category, items) in grouped {
            let heading = gtk::Label::new(Some(category.title()));
            heading.set_xalign(0.0);
            heading.set_margin_top(6);
            heading.style_context().add_class("row-title");
            self.categories_box.pack_start(&heading, false, false, 0);

            let list = gtk::ListBox::new();
            list.set_selection_mode(gtk::SelectionMode::None);
            list.style_context().add_class("card-list");

            for s in items {
                let row = gtk::ListBoxRow::new();
                row.set_activatable(true);
                row.set_widget_name(&s.id);

                let hbox = gtk::Box::new(gtk::Orientation::Horizontal, 12);
                hbox.set_margin_start(14);
                hbox.set_margin_end(14);
                hbox.set_margin_top(10);
                hbox.set_margin_bottom(10);

                let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
                let title_lbl = gtk::Label::new(Some(&s.label));
                title_lbl.set_xalign(0.0);
                let sub_lbl = dim_label(s.scope.source_label());
                text.pack_start(&title_lbl, false, false, 0);
                text.pack_start(&sub_lbl, false, false, 0);
                hbox.pack_start(&text, true, true, 0);

                let is_rec = recording.as_deref() == Some(s.id.as_str());
                let accel_text = if is_rec {
                    "Press new shortcut…".to_owned()
                } else {
                    format_accelerator_display(&s.accelerator)
                };
                let accel_lbl = gtk::Label::new(Some(&accel_text));
                accel_lbl.set_valign(gtk::Align::Center);
                if !is_rec {
                    accel_lbl.style_context().add_class("dim-label");
                }
                hbox.pack_end(&accel_lbl, false, false, 0);

                row.add(&hbox);
                list.add(&row);
            }

            let recording_ref = &self.recording_id;
            let _ = recording_ref;
            self.categories_box.pack_start(&card(&list), false, false, 0);

            // Connect row activation per category list.
            let root_ref = self.root.clone();
            let list_weak = list.downgrade();
            let _ = (root_ref, list_weak);
        }

        self.categories_box.show_all();
    }
}

fn connect_events(page: &Rc<KeyboardShortcutsPage>) {
    {
        let p = page.clone();
        page.search.connect_search_changed(move |_| {
            p.rebuild_list();
        });
    }

    {
        let p = page.clone();
        page.reset_btn.connect_clicked(move |_| {
            let parent = p
                .root
                .toplevel()
                .and_then(|w| w.downcast::<gtk::Window>().ok());
            let dialog = gtk::MessageDialog::new(
                parent.as_ref(),
                gtk::DialogFlags::MODAL | gtk::DialogFlags::DESTROY_WITH_PARENT,
                gtk::MessageType::Question,
                gtk::ButtonsType::None,
                "Reset Keyboard Shortcuts?",
            );
            dialog.set_secondary_text(Some(
                "All custom XFCE keyboard shortcuts will be restored to their defaults. Other settings will not be changed.",
            ));
            dialog.add_button("Cancel", gtk::ResponseType::Cancel);
            let reset = dialog.add_button("Reset", gtk::ResponseType::Accept);
            reset.style_context().add_class("destructive-action");
            let resp = dialog.run();
            dialog.close();
            if resp == gtk::ResponseType::Accept {
                if let Err(err) = keyboard_config::reset_shortcuts() {
                    p.notice.set_text(&err);
                    p.notice.show();
                } else {
                    p.reload();
                }
            }
        });
    }

    // Attach click & key-capture handlers when the subpage is mapped.
    let p_map = page.clone();
    page.root.connect_map(move |root| {
        p_map.reload();
        if !p_map.key_handler_connected.replace(true) {
            if let Some(win) = root.toplevel().and_then(|w| w.downcast::<gtk::Window>().ok()) {
                let p_key = p_map.clone();
                win.connect_key_press_event(move |window, event| {
                    let Some(rec_id) = p_key.recording_id.borrow().clone() else {
                        return glib::Propagation::Proceed;
                    };
                    if event.keyval() == gdk::keys::constants::Escape {
                        p_key.cancel_recording();
                        return glib::Propagation::Stop;
                    }
                    let Some(new_accel) =
                        key_event_to_accelerator(event.keyval(), event.state())
                    else {
                        return glib::Propagation::Stop;
                    };
                    apply_recorded_shortcut(&p_key, window, &rec_id, &new_accel);
                    glib::Propagation::Stop
                });
            }
        }
    });

    // Re-attach row-activated handlers whenever categories_box is rebuilt.
    let p_add = page.clone();
    page.categories_box.connect_add(move |_, child| {
        if let Ok(frame) = child.clone().downcast::<gtk::Frame>() {
            if let Some(list) = frame.child().and_then(|c| c.downcast::<gtk::ListBox>().ok()) {
                let p_row = p_add.clone();
                list.connect_row_activated(move |_, row| {
                    let id = row.widget_name().to_string();
                    if id.is_empty() {
                        return;
                    }
                    p_row.notice.hide();
                    let already = p_row.recording_id.borrow().as_deref() == Some(id.as_str());
                    if already {
                        *p_row.recording_id.borrow_mut() = None;
                    } else {
                        *p_row.recording_id.borrow_mut() = Some(id);
                    }
                    p_row.rebuild_list();
                });
            }
        }
    });
}

fn apply_recorded_shortcut(
    page: &Rc<KeyboardShortcutsPage>,
    window: &gtk::Window,
    rec_id: &str,
    new_accel: &str,
) {
    let target = {
        let list = page.shortcuts.borrow();
        list.iter().find(|s| s.id == rec_id).cloned()
    };
    let Some(target) = target else {
        page.cancel_recording();
        return;
    };

    let conflict = {
        let list = page.shortcuts.borrow();
        find_conflict(&list, new_accel, &target.id).cloned()
    };

    if let Some(conflicting) = conflict {
        let dialog = gtk::MessageDialog::new(
            Some(window),
            gtk::DialogFlags::MODAL | gtk::DialogFlags::DESTROY_WITH_PARENT,
            gtk::MessageType::Warning,
            gtk::ButtonsType::None,
            "Shortcut Already in Use",
        );
        let display = format_accelerator_display(new_accel);
        dialog.set_secondary_text(Some(&format!(
            "“{display}” is currently assigned to “{}”. Replace it?",
            conflicting.label
        )));
        dialog.add_button("Cancel", gtk::ResponseType::Cancel);
        let replace = dialog.add_button("Replace", gtk::ResponseType::Accept);
        replace.style_context().add_class("destructive-action");
        let resp = dialog.run();
        dialog.close();
        if resp != gtk::ResponseType::Accept {
            page.cancel_recording();
            return;
        }
    }

    *page.recording_id.borrow_mut() = None;
    match keyboard_config::set_shortcut(&target, new_accel) {
        Ok(()) => page.reload(),
        Err(err) => {
            page.notice.set_text(&err);
            page.notice.show();
            page.rebuild_list();
        }
    }
}
