//! Shared building blocks. Pages should use these so every page looks the same
//! and follows the GTK theme with no custom CSS.

use gtk::prelude::*;
use std::cell::RefCell;
use std::rc::Rc;

pub type BackAction = Rc<dyn Fn()>;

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
    subpage: Rc<RefCell<Option<(String, BackAction)>>>,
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
            subpage: Rc::new(RefCell::new(None)),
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
        if let Some((_, back)) = self.subpage.borrow_mut().take() {
            back();
        }
        *self.page.borrow_mut() = page.to_owned();
        self.update_breadcrumb();
        self.set_back_enabled(false);
    }

    pub fn show_subpage(&self, title: &str, back: BackAction) {
        *self.subpage.borrow_mut() = Some((title.to_owned(), back));
        self.back_button.set_no_show_all(false);
        self.back_button.show_all();
        self.set_back_enabled(true);
        self.update_breadcrumb();
    }

    pub fn back_from_subpage(&self) -> bool {
        let Some((_, back)) = self.subpage.borrow_mut().take() else {
            return false;
        };
        back();
        self.update_breadcrumb();
        self.set_back_enabled(false);
        true
    }

    pub fn set_back_enabled(&self, enabled: bool) {
        let visible = self.subpage.borrow().is_some();
        self.back_button.set_sensitive(visible && enabled);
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
        let markup = if let Some((subpage, _)) = self.subpage.borrow().as_ref() {
            format!(
                "{}  /  <b>{}</b>",
                page,
                gtk::glib::markup_escape_text(subpage)
            )
        } else {
            format!("<b>{page}</b>")
        };
        self.breadcrumb.set_markup(&markup);
    }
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

/// Adds a bordered list (one section) containing `rows` to `body`.
pub fn add_boxed_list(body: &gtk::Box, rows: Vec<gtk::ListBoxRow>) {
    let frame = gtk::Frame::new(None);
    frame.set_margin_top(18);

    let list = gtk::ListBox::new();
    list.set_selection_mode(gtk::SelectionMode::None);
    list.set_header_func(Some(Box::new(|row, before| {
        if before.is_some() && row.header().is_none() {
            row.set_header(Some(&gtk::Separator::new(gtk::Orientation::Horizontal)));
        }
    })));
    for row in rows {
        list.add(&row);
    }
    frame.add(&list);
    body.pack_start(&frame, false, false, 0);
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
