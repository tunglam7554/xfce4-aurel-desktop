use crate::pages::language_config;
use crate::pages::locale_lists::{card, Kind, LocaleLists};
use crate::pages::region::RegionPage;
use crate::widgets::{dim_label, PageHeader};
use gtk::glib;
use gtk::prelude::*;
use std::cell::Cell;
use std::rc::Rc;

pub fn build(page_body: &gtk::Box, page_header: PageHeader) {
    let stack = gtk::Stack::new();
    stack.set_transition_type(gtk::StackTransitionType::SlideLeftRight);
    stack.set_transition_duration(180);
    stack.set_vhomogeneous(false);
    let main = gtk::Box::new(gtk::Orientation::Vertical, 6);
    let sub = gtk::Box::new(gtk::Orientation::Vertical, 12);
    stack.add_named(&main, "main");
    stack.add_named(&sub, "language");
    let region_sub = gtk::Box::new(gtk::Orientation::Vertical, 12);
    stack.add_named(&region_sub, "region");
    page_body.pack_start(&stack, true, true, 0);

    // --- Overview ---
    let language_value = value_label(&language_config::display_name(&language_config::current_language()));
    let language_row = nav_row("Language", &language_value);
    let region_value = value_label(&language_config::display_name(&language_config::current_region()));
    let region_row = nav_row("Regional Formats", &region_value);
    for (title, row) in [
        ("Language", &language_row),
        ("Regional Formats", &region_row),
    ] {
        let heading = gtk::Label::new(None);
        heading.set_markup(&format!("<b>{}</b>", glib::markup_escape_text(title)));
        heading.set_xalign(0.0);
        heading.set_margin_top(12);
        main.pack_start(&heading, false, false, 0);
        main.pack_start(&card(row), false, false, 0);
    }
    let region = RegionPage::new(&region_sub, &region_value);
    // The app has one guard per page; the Language subpage saves at once.
    {
        let region = region.clone();
        page_header.set_unsaved_guard("language", Rc::new(move || region.dirty()));
    }
    {
        let region = region.clone();
        stack.connect_unmap(move |_| region.discard());
    }

    // --- Language subpage ---
    sub.pack_start(
        &dim_label("Choose the display language. The change takes effect the next time you log in."),
        false,
        false,
        0,
    );
    let view = LocaleLists::new(Kind::Language, &sub, &language_value, |_, _| {});

    // --- Navigation ---
    open_on_click(&language_row, "Language", "language", "main", &stack, &page_header, move || {
        // Built on first visit to keep application startup fast.
        view.open();
    });
    open_on_click(&region_row, "Regional Formats", "region", "main", &stack, &page_header, move || region.open());
}

/// Shows a subpage from the top and restores the scroll position on Back.
pub(crate) fn open_on_click(
    row: &gtk::ListBox,
    title: &'static str,
    name: &'static str,
    parent: &'static str,
    stack: &gtk::Stack,
    header: &PageHeader,
    prepare: impl Fn() + 'static,
) {
    let (stack, header) = (stack.clone(), header.clone());
    let position = Rc::new(Cell::new(0.0));
    row.connect_row_activated(move |list, _| {
        prepare();
        let scrolled = list
            .ancestor(gtk::ScrolledWindow::static_type())
            .and_then(|w| w.downcast::<gtk::ScrolledWindow>().ok());
        if let Some(ref s) = scrolled {
            position.set(s.vadjustment().value());
            s.vadjustment().set_value(0.0);
        }
        stack.set_visible_child_name(name);
        let (stack, position) = (stack.clone(), position.clone());
        header.show_subpage(
            title,
            Rc::new(move || {
                stack.set_visible_child_name(parent);
                if let Some(ref s) = scrolled {
                    s.vadjustment().set_value(position.get());
                }
            }),
        );
    });
}

fn value_label(text: &str) -> gtk::Label {
    let label = gtk::Label::new(Some(text));
    label.style_context().add_class("dim-label");
    label.set_ellipsize(gtk::pango::EllipsizeMode::End);
    label
}

/// A one-row list, so the whole row is clickable and keyboard accessible.
pub(crate) fn nav_row(title: &str, value: &gtk::Label) -> gtk::ListBox {
    let content = gtk::Box::new(gtk::Orientation::Horizontal, 16);
    content.set_border_width(14);
    let title = gtk::Label::new(Some(title));
    title.style_context().add_class("row-title");
    content.pack_start(&title, false, false, 0);
    content.pack_end(
        &gtk::Image::from_icon_name(Some("go-next-symbolic"), gtk::IconSize::Menu),
        false,
        false,
        0,
    );
    content.pack_end(value, false, false, 0);
    let list = gtk::ListBox::new();
    list.set_selection_mode(gtk::SelectionMode::None);
    list.add(&content);
    list
}
