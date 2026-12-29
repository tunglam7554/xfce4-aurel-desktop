//! Shared building blocks. Pages should use these so every page looks the same
//! and follows the GTK theme with no custom CSS.

use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::rc::Rc;

pub type BackAction = Rc<dyn Fn()>;
pub type UnsavedGuard = Rc<dyn Fn() -> bool>;

/// Keep the mouse wheel from changing a dropdown's active item; send it to the page scroller.
pub fn prevent_combo_wheel_change(combo: &gtk::ComboBoxText) {
    prevent_widget_wheel_change(combo);
}

/// Keep the mouse wheel from changing a spin button's value; send it to the page scroller.
pub fn prevent_spin_wheel_change(spin: &gtk::SpinButton) {
    prevent_widget_wheel_change(spin);
}

fn prevent_widget_wheel_change<W: IsA<gtk::Widget>>(widget: &W) {
    widget.connect_scroll_event(|widget, event| {
        if let Some(scrolled) = widget
            .ancestor(gtk::ScrolledWindow::static_type())
            .and_then(|widget| widget.downcast::<gtk::ScrolledWindow>().ok())
        {
            let amount = match event.direction() {
                gtk::gdk::ScrollDirection::Up => -48.0,
                gtk::gdk::ScrollDirection::Down => 48.0,
                gtk::gdk::ScrollDirection::Smooth => event.delta().1 * 48.0,
                _ => 0.0,
            };
            let adjustment = scrolled.vadjustment();
            let max_value = (adjustment.upper() - adjustment.page_size()).max(adjustment.lower());
            adjustment.set_value(
                (adjustment.value() + amount).clamp(adjustment.lower(), max_value),
            );
        }
        gtk::glib::Propagation::Stop
    });
}

/// Fixed page navigation shared by the page stack and in-page subpages.
#[derive(Clone)]
pub struct PageHeader {
    widget: gtk::Box,
    back_button: gtk::Button,
    breadcrumb: gtk::Label,
    page: Rc<RefCell<String>>,
    /// Open subpages, outermost first.
    subpages: Rc<RefCell<Vec<(String, BackAction)>>>,
    unsaved_guards: Rc<RefCell<HashMap<String, UnsavedGuard>>>,
}

impl PageHeader {
    pub fn new() -> Self {
        let widget = gtk::Box::new(gtk::Orientation::Horizontal, 14);
        widget.set_margin_start(32);
        widget.set_margin_end(32);
        widget.set_margin_top(10);
        widget.set_margin_bottom(10);
        widget.style_context().add_class("settings-page-header");

        let back_button = gtk::Button::new();
        back_button.set_relief(gtk::ReliefStyle::None);
        back_button.set_tooltip_text(Some("Back"));
        back_button.set_size_request(40, 40);
        back_button.set_hexpand(false);
        back_button.set_vexpand(false);
        back_button.set_halign(gtk::Align::Center);
        back_button.set_valign(gtk::Align::Center);
        back_button.set_sensitive(false);
        back_button.style_context().add_class("page-back-button");
        back_button.set_no_show_all(true);
        back_button.hide();
        back_button.add(&gtk::Image::from_icon_name(
            Some("go-previous-symbolic"),
            gtk::IconSize::Button,
        ));
        widget.pack_start(&back_button, false, false, 0);

        let breadcrumb = gtk::Label::new(None);
        breadcrumb.set_xalign(0.0);
        breadcrumb.style_context().add_class("breadcrumb-label");
        widget.pack_start(&breadcrumb, true, true, 0);

        let header = Self {
            widget,
            back_button,
            breadcrumb,
            page: Rc::new(RefCell::new("Settings".into())),
            subpages: Rc::default(),
            unsaved_guards: Rc::new(RefCell::new(HashMap::new())),
        };
        header.update_breadcrumb();
        header
    }

    pub fn widget(&self) -> gtk::Box {
        self.widget.clone()
    }

    pub fn back_button(&self) -> gtk::Button {
        self.back_button.clone()
    }

    pub fn set_page(&self, page: &str) {
        while self.pop_subpage() {}
        *self.page.borrow_mut() = page.to_owned();
        self.update_breadcrumb();
        self.set_back_enabled(false);
    }

    pub fn set_unsaved_guard(&self, page_id: &str, guard: UnsavedGuard) {
        self.unsaved_guards
            .borrow_mut()
            .insert(page_id.to_owned(), guard);
    }

    pub fn has_unsaved_changes(&self, page_id: &str) -> bool {
        self.unsaved_guards
            .borrow()
            .get(page_id)
            .is_some_and(|guard| guard())
    }

    pub fn show_subpage(&self, title: &str, back: BackAction) {
        self.subpages.borrow_mut().push((title.to_owned(), back));
        self.back_button.set_no_show_all(false);
        self.back_button.show_all();
        self.set_back_enabled(true);
        self.update_breadcrumb();
    }

    pub fn back_from_subpage(&self) -> bool {
        if !self.pop_subpage() {
            return false;
        }
        self.update_breadcrumb();
        self.set_back_enabled(true);
        true
    }

    fn pop_subpage(&self) -> bool {
        // Release the borrow before running the action.
        let subpage = self.subpages.borrow_mut().pop();
        let Some((_, back)) = subpage else {
            return false;
        };
        back();
        true
    }

    pub fn set_back_enabled(&self, _enabled: bool) {
        // Inside a subpage, Back always works, whatever the page history holds.
        let visible = !self.subpages.borrow().is_empty();
        self.back_button.set_sensitive(visible);
        if visible {
            self.back_button.set_no_show_all(false);
            self.back_button.show_all();
        } else {
            self.back_button.set_no_show_all(true);
            self.back_button.hide();
        }
    }

    fn update_breadcrumb(&self) {
        let page = gtk::glib::markup_escape_text(&self.page.borrow());
        let mut parts = vec![page.to_string()];
        parts.extend(
            self.subpages
                .borrow()
                .iter()
                .map(|(title, _)| gtk::glib::markup_escape_text(title).to_string()),
        );
        if let Some(last) = parts.last_mut() {
            *last = format!("<b>{last}</b>");
        }
        let markup = parts.join("  /  ");
        self.breadcrumb.set_markup(&markup);
    }
}

/// Calls `load_more` while the end of `list` is near the bottom of the page.
/// `load_more` appends the next rows, or nothing once all of them are shown.
/// The list must be the last widget of its scrolled page.
pub fn infinite_scroll(list: &gtk::ListBox, load_more: impl Fn() + 'static) {
    const THRESHOLD: f64 = 200.0;
    let load_more = Rc::new(load_more);
    let queued = Rc::new(Cell::new(false));
    let weak = list.downgrade();
    // Checked when idle: rows must not be added during a size allocation.
    let check: Rc<dyn Fn()> = Rc::new(move || {
        if queued.replace(true) {
            return;
        }
        let (weak, queued, load_more) = (weak.clone(), queued.clone(), load_more.clone());
        gtk::glib::idle_add_local_once(move || {
            queued.set(false);
            let Some(list) = weak.upgrade().filter(|list| list.is_mapped()) else {
                return;
            };
            let Some(scrolled) = list
                .ancestor(gtk::ScrolledWindow::static_type())
                .and_then(|w| w.downcast::<gtk::ScrolledWindow>().ok())
            else {
                return;
            };
            let adj = scrolled.vadjustment();
            if adj.upper() - adj.page_size() - adj.value() < THRESHOLD {
                load_more();
            }
        });
    });

    let on_add = check.clone();
    list.connect_add(move |_, _| on_add());
    let connected = Cell::new(false);
    list.connect_map(move |list| {
        let scrolled = list
            .ancestor(gtk::ScrolledWindow::static_type())
            .and_then(|w| w.downcast::<gtk::ScrolledWindow>().ok());
        if let Some(scrolled) = scrolled {
            if !connected.replace(true) {
                let adj = scrolled.vadjustment();
                let on_scroll = check.clone();
                adj.connect_value_changed(move |_| on_scroll());
                let on_resize = check.clone();
                adj.connect_changed(move |_| on_resize());
            }
        }
        check();
    });
}

/// Scrollable page content. The fixed breadcrumb header sits above the page
/// stack, so only this body scrolls.
pub fn page_shell(description: &str) -> (gtk::ScrolledWindow, gtk::Box) {
    let body = gtk::Box::new(gtk::Orientation::Vertical, 6);
    body.set_margin_start(32);
    body.set_margin_end(32);
    body.set_margin_top(24);
    body.set_margin_bottom(24);

    if !description.is_empty() {
        body.pack_start(&dim_label(description), false, false, 0);
    }

    let scrolled = gtk::ScrolledWindow::new(gtk::Adjustment::NONE, gtk::Adjustment::NONE);
    scrolled.set_policy(gtk::PolicyType::Never, gtk::PolicyType::Automatic);
    scrolled.add(&body);
    (scrolled, body)
}

/// Left-aligned, wrapping label in the theme's dimmed color.
pub fn dim_label(text: &str) -> gtk::Label {
    let label = gtk::Label::new(Some(text));
    label.set_xalign(0.0);
    label.set_line_wrap(true);
    label.style_context().add_class("dim-label");
    label
}

/// Pulsing placeholder shown while an image is still loading.
pub fn skeleton(width: i32, height: i32) -> gtk::Box {
    let block = gtk::Box::new(gtk::Orientation::Horizontal, 0);
    block.set_size_request(width, height);
    block.set_valign(gtk::Align::Center);
    block.style_context().add_class("skeleton");
    block
}

/// Loads a scaled image without blocking the interface, from the disk cache
/// when this file has been decoded before.
pub fn load_image(
    path: &std::path::Path,
    width: i32,
    height: i32,
    on_done: impl FnOnce(Option<gtk::gdk_pixbuf::Pixbuf>) + 'static,
) {
    let entry = crate::cache::entry(path, &format!("{width}x{height}"));
    let cached = entry.clone().filter(|entry| entry.is_file());
    let is_cached = cached.is_some();
    let source = cached.unwrap_or_else(|| path.to_owned());
    let original = path.to_owned();
    gtk::gio::File::for_path(source).read_async(
        gtk::glib::Priority::LOW,
        gtk::gio::Cancellable::NONE,
        move |stream| {
            let Ok(stream) = stream else { return on_done(None) };
            gtk::gdk_pixbuf::Pixbuf::from_stream_at_scale_async(
                &stream,
                width,
                height,
                true,
                gtk::gio::Cancellable::NONE,
                move |pixbuf| match (pixbuf, entry) {
                    (Ok(pixbuf), Some(entry)) => {
                        if !is_cached {
                            crate::cache::store(&entry, &pixbuf);
                        }
                        on_done(Some(pixbuf));
                    }
                    (Ok(pixbuf), None) => on_done(Some(pixbuf)),
                    // A damaged cache file is dropped and the original is read.
                    (Err(_), Some(entry)) if is_cached => {
                        let _ = std::fs::remove_file(entry);
                        load_image(&original, width, height, on_done);
                    }
                    (Err(_), _) => on_done(None),
                },
            );
        },
    );
}

/// Runs `work` on a background thread and invokes `on_done` on the GTK main thread.
pub fn spawn_async<T, W, F>(work: W, on_done: F)
where
    T: Send + 'static,
    W: FnOnce() -> T + Send + 'static,
    F: FnOnce(T) + 'static,
{
    let (tx, rx) = std::sync::mpsc::channel();
    std::thread::spawn(move || {
        let _ = tx.send(work());
    });
    let on_done = RefCell::new(Some(on_done));
    gtk::glib::timeout_add_local(std::time::Duration::from_millis(16), move || {
        match rx.try_recv() {
            Ok(value) => {
                if let Some(callback) = on_done.borrow_mut().take() {
                    callback(value);
                }
                gtk::glib::ControlFlow::Break
            }
            Err(std::sync::mpsc::TryRecvError::Empty) => gtk::glib::ControlFlow::Continue,
            Err(std::sync::mpsc::TryRecvError::Disconnected) => gtk::glib::ControlFlow::Break,
        }
    });
}

/// Row with a title on the left and a selectable value on the right.
pub fn info_row(title: &str, value: &str) -> gtk::ListBoxRow {
    let (hbox, row) = row_shell();

    let t = gtk::Label::new(Some(title));
    t.set_xalign(0.0);
    t.set_valign(gtk::Align::Start);
    hbox.pack_start(&t, false, false, 0);

    let v = gtk::Label::new(Some(value));
    v.set_xalign(1.0);
    v.set_justify(gtk::Justification::Right);
    v.set_line_wrap(true);
    v.set_selectable(true);
    v.style_context().add_class("dim-label");
    hbox.pack_end(&v, true, true, 0);
    row
}

fn row_shell() -> (gtk::Box, gtk::ListBoxRow) {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let hbox = gtk::Box::new(gtk::Orientation::Horizontal, 16);
    hbox.set_margin_start(14);
    hbox.set_margin_end(14);
    hbox.set_margin_top(10);
    hbox.set_margin_bottom(10);
    row.add(&hbox);
    (hbox, row)
}

/// Stops the mouse wheel from changing a control's value. The wheel scrolls the
/// page underneath instead.
pub fn ignore_scroll(control: &impl IsA<gtk::Widget>) {
    control.connect_scroll_event(|control, _| {
        // Skip GTK's own handler, but let the event reach the scrolled page.
        control.stop_signal_emission_by_name("scroll-event");
        gtk::glib::Propagation::Proceed
    });
}

/// A dropdown that the mouse wheel does not change.
pub fn combo_box() -> gtk::ComboBoxText {
    let combo = gtk::ComboBoxText::new();
    ignore_scroll(&combo);
    combo
}
