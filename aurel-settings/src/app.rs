use crate::{pages::PAGES, widgets};
use gtk::prelude::*;
use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

type Unbuilt = Rc<RefCell<HashMap<&'static str, (&'static crate::pages::Page, gtk::Box)>>>;

pub fn run() {
    let app = gtk::Application::new(Some("com.aurel.Settings"), Default::default());
    app.connect_activate(build_ui);
    app.run();
}

fn build_ui(app: &gtk::Application) {
    load_app_css();
    crate::cache::prune();
    // The system "Settings" icon from the active icon theme.
    gtk::Window::set_default_icon_name("preferences-system");
    let window = gtk::ApplicationWindow::new(app);
    window.set_default_size(1000, 680);
    window.set_position(gtk::WindowPosition::Center);

    let header = gtk::HeaderBar::new();
    header.set_show_close_button(true);
    header.set_title(Some("Settings"));
    window.set_titlebar(Some(&header));

    // One stack child per registered page
    let stack = gtk::Stack::new();
    stack.set_hexpand(true);
    stack.set_hhomogeneous(false);
    stack.set_vhomogeneous(false);
    let page_header = widgets::PageHeader::new();
    // Pages start as empty shells and are built on first visit, so startup
    // does not wait for every page to read its settings.
    let mut unbuilt = HashMap::new();
    for page in PAGES {
        let description = if page.id == "appearance" {
            ""
        } else {
            page.description
        };
        let (scrolled, body) = widgets::page_shell(description);
        unbuilt.insert(page.id, (page, body));
        stack.add_named(&scrolled, page.id);
    }
    let unbuilt: Unbuilt = Rc::new(RefCell::new(unbuilt));

    // Sidebar: search + page list
    let search = gtk::SearchEntry::new();
    search.set_placeholder_text(Some("Search settings"));
    search.set_size_request(-1, 42);
    search.set_margin_start(8);
    search.set_margin_end(8);
    search.set_margin_top(8);
    search.set_margin_bottom(8);

    let list = gtk::ListBox::new();
    list.set_selection_mode(gtk::SelectionMode::Single);
    list.set_margin_bottom(10);
    list.style_context().add_class("settings-navigation");
    let current_page = Rc::new(RefCell::new(None::<String>));
    let page_history = Rc::new(RefCell::new(Vec::<String>::new()));
    let mut active_group = "";
    for page in PAGES {
        if page.group != active_group {
            if !active_group.is_empty() {
                let separator_row = gtk::ListBoxRow::new();
                separator_row.set_selectable(false);
                separator_row.set_activatable(false);
                let separator = gtk::Separator::new(gtk::Orientation::Horizontal);
                separator.set_margin_start(10);
                separator.set_margin_end(10);
                separator_row.add(&separator);
                list.add(&separator_row);
            }
            let header_row = gtk::ListBoxRow::new();
            header_row.set_selectable(false);
            header_row.set_activatable(false);
            let header_label = gtk::Label::new(None);
            header_label.set_markup(&format!("<small><b>{}</b></small>", page.group));
            header_label.set_xalign(0.0);
            header_label.set_margin_start(12);
            header_label.set_margin_end(8);
            header_label.set_margin_top(8);
            header_label.set_margin_bottom(3);
            header_label.style_context().add_class("dim-label");
            header_row.add(&header_label);
            list.add(&header_row);
            active_group = page.group;
        }
        list.add(&navigation_row(page));
    }

    {
        let stack = stack.clone();
        let list_for_nav = list.clone();
        let page_header = page_header.clone();
        let current_page = current_page.clone();
        let page_history = page_history.clone();
        let unbuilt = unbuilt.clone();
        list.connect_row_selected(move |_, row| {
            if let Some(row) = row {
                navigate_to_page(
                    &row.widget_name(),
                    &list_for_nav,
                    &stack,
                    &page_header,
                    &current_page,
                    &page_history,
                    &unbuilt,
                    true,
                );
            }
        });
    }
    {
        let list = list.clone();
        search.connect_search_changed(move |entry| {
            let query = entry.text().trim().to_lowercase();
            if query.is_empty() {
                return;
            }
            if let Some(page) = PAGES.iter().find(|page| page.name.to_lowercase().contains(&query)) {
                select_page(&list, page.id);
            }
        });
    }

    let scrolled = gtk::ScrolledWindow::new(gtk::Adjustment::NONE, gtk::Adjustment::NONE);
    scrolled.set_policy(gtk::PolicyType::Never, gtk::PolicyType::Automatic);
    scrolled.set_propagate_natural_width(false);
    scrolled.set_propagate_natural_height(false);
    scrolled.set_min_content_height(0);
    scrolled.set_vexpand(true);
    scrolled.add(&list);

    let sidebar = gtk::Box::new(gtk::Orientation::Vertical, 0);
    sidebar.set_size_request(240, -1);
    sidebar.style_context().add_class("settings-sidebar");

    // Keep the search field itself as the only focusable control in this area.
    sidebar.pack_start(&search, false, false, 0);
    sidebar.pack_start(&scrolled, true, true, 0);

    {
        let stack = stack.clone();
        let list = list.clone();
        let page_header = page_header.clone();
        let current_page = current_page.clone();
        let page_history = page_history.clone();
        let unbuilt = unbuilt.clone();
        page_header.back_button().connect_clicked(move |_| {
            if page_header.back_from_subpage() {
                page_header.set_back_enabled(!page_history.borrow().is_empty());
                return;
            }
            let previous = page_history.borrow_mut().pop();
            if let Some(previous) = previous {
                navigate_to_page(
                    &previous,
                    &list,
                    &stack,
                    &page_header,
                    &current_page,
                    &page_history,
                    &unbuilt,
                    false,
                );
            } else {
                page_header.set_back_enabled(false);
            }
        });
    }

    let root = gtk::Box::new(gtk::Orientation::Horizontal, 0);
    root.pack_start(&sidebar, false, false, 0);
    let page_content = gtk::Box::new(gtk::Orientation::Vertical, 0);
    page_content.pack_start(&page_header.widget(), false, false, 0);
    page_content.pack_start(&stack, true, true, 0);
    root.pack_start(&page_content, true, true, 0);
    window.add(&root);

    {
        let back = page_header.back_button();
        window.connect_key_press_event(move |window, event| {
            // Escape first clears a search field that has text.
            let searching = window
                .focused_widget()
                .and_then(|w| w.downcast::<gtk::SearchEntry>().ok())
                .is_some_and(|entry| !entry.text().is_empty());
            if event.keyval() == gtk::gdk::keys::constants::Escape
                && !searching
                && back.is_visible()
                && back.is_sensitive()
            {
                back.clicked();
                return gtk::glib::Propagation::Stop;
            }
            gtk::glib::Propagation::Proceed
        });
    }

    select_page(&list, "network");
    window.show_all();
}

fn navigate_to_page(
    page_id: &str,
    list: &gtk::ListBox,
    stack: &gtk::Stack,
    page_header: &widgets::PageHeader,
    current_page: &Rc<RefCell<Option<String>>>,
    page_history: &Rc<RefCell<Vec<String>>>,
    unbuilt: &Unbuilt,
    record_history: bool,
) {
    if current_page.borrow().as_deref() == Some(page_id) {
        if page_header.back_from_subpage() {
            page_header.set_back_enabled(!page_history.borrow().is_empty());
        }
        return;
    }

    let previous = current_page.borrow().clone();
    if let Some(ref prev_id) = previous {
        if page_header.has_unsaved_changes(prev_id) {
            let parent = stack
                .toplevel()
                .and_then(|w| w.downcast::<gtk::Window>().ok());
            let dialog = gtk::MessageDialog::new(
                parent.as_ref(),
                gtk::DialogFlags::MODAL | gtk::DialogFlags::DESTROY_WITH_PARENT,
                gtk::MessageType::Warning,
                gtk::ButtonsType::None,
                "You have unsaved changes",
            );
            dialog.set_secondary_text(Some(
                "Discard your unsaved edits and leave this page?",
            ));
            dialog.add_button("Stay", gtk::ResponseType::Cancel);
            let discard = dialog.add_button("Discard Changes", gtk::ResponseType::Accept);
            discard.style_context().add_class("destructive-action");
            let response = dialog.run();
            dialog.close();
            if response != gtk::ResponseType::Accept {
                select_page(list, prev_id);
                return;
            }
        }
    }
    if record_history {
        if let Some(previous) = previous {
            page_history.borrow_mut().push(previous);
        }
    }
    *current_page.borrow_mut() = Some(page_id.to_owned());
    if let Some(page) = PAGES.iter().find(|page| page.id == page_id) {
        page_header.set_page(page.name);
    }
    // Release the borrow before building: a page may trigger navigation.
    let pending = unbuilt.borrow_mut().remove(page_id);
    if let Some((page, body)) = pending {
        (page.build)(&body, page_header.clone());
        body.show_all();
    }
    stack.set_visible_child_name(page_id);
    page_header.set_back_enabled(!page_history.borrow().is_empty());
    select_page(list, page_id);
}

fn load_app_css() {
    let provider = gtk::CssProvider::new();
    if let Err(error) = provider.load_from_data(include_str!("../theme/style.css").as_bytes()) {
        eprintln!("Aurel Settings could not load its GTK stylesheet: {error}");
        return;
    }
    if let Some(screen) = gtk::gdk::Screen::default() {
        gtk::StyleContext::add_provider_for_screen(
            &screen,
            &provider,
            gtk::STYLE_PROVIDER_PRIORITY_APPLICATION,
        );
    } else {
        eprintln!("Aurel Settings could not find a GTK display to apply its stylesheet");
    }
}

fn navigation_row(page: &crate::pages::Page) -> gtk::ListBoxRow {
    let row = gtk::ListBoxRow::new();
    row.set_widget_name(page.id);
    let content = gtk::Box::new(gtk::Orientation::Horizontal, 10);
    content.set_margin_start(10);
    content.set_margin_end(10);
    content.set_margin_top(6);
    content.set_margin_bottom(6);
    content.pack_start(
        &gtk::Image::from_icon_name(Some(page.icon), gtk::IconSize::Menu),
        false,
        false,
        0,
    );
    let label = gtk::Label::new(Some(page.name));
    label.set_xalign(0.0);
    label.set_ellipsize(gtk::pango::EllipsizeMode::End);
    content.pack_start(&label, true, true, 0);
    row.add(&content);
    row
}

fn select_page(list: &gtk::ListBox, page_id: &str) {
    for child in list.children() {
        if let Ok(row) = child.downcast::<gtk::ListBoxRow>() {
            if row.widget_name() == page_id {
                list.select_row(Some(&row));
                break;
            }
        }
    }
}
