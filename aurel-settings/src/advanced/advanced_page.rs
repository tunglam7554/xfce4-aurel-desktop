use super::settings_app::SettingsApp;
use super::settings_discovery::discover;
use super::settings_launcher::{launch, LaunchError};
use super::settings_metadata::DEFAULT_ICON;
use crate::pages::locale_lists::card;
use crate::widgets::{dim_label, spawn_async, PageHeader};
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::path::{Path, PathBuf};
use std::rc::Rc;

struct View {
    search: gtk::SearchEntry,
    grid_button: gtk::RadioButton,
    stack: gtk::Stack,
    grid: gtk::FlowBox,
    list: gtk::ListBox,
    empty: gtk::Label,
    apps: RefCell<Vec<SettingsApp>>,
    /// Apps currently shown, in the same order as the list rows.
    visible: RefCell<Vec<SettingsApp>>,
    loaded: Cell<bool>,
}

pub fn build(body: &gtk::Box, _page_header: PageHeader) {
    let toolbar = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    toolbar.set_margin_top(12);
    toolbar.set_margin_bottom(12);

    let search = gtk::SearchEntry::new();
    search.set_placeholder_text(Some("Search advanced settings"));
    toolbar.pack_start(&search, true, true, 0);

    let grid_button = gtk::RadioButton::new();
    let list_button = gtk::RadioButton::from_widget(&grid_button);
    let switcher = gtk::Box::new(gtk::Orientation::Horizontal, 0);
    switcher.style_context().add_class("linked");
    for (button, icon, tooltip) in [
        (&grid_button, "view-grid-symbolic", "Grid view"),
        (&list_button, "view-list-symbolic", "List view"),
    ] {
        button.set_mode(false);
        button.set_image(Some(&gtk::Image::from_icon_name(
            Some(icon),
            gtk::IconSize::Button,
        )));
        button.set_tooltip_text(Some(tooltip));
        switcher.pack_start(button, false, false, 0);
    }
    if grid_was_last_used(&view_mode_file()) {
        grid_button.set_active(true);
    } else {
        list_button.set_active(true);
    }
    toolbar.pack_end(&switcher, false, false, 0);
    body.pack_start(&toolbar, false, false, 0);

    let stack = gtk::Stack::new();
    stack.set_vhomogeneous(false);

    let empty = dim_label("Looking for settings applications…");
    empty.set_xalign(0.5);
    empty.set_justify(gtk::Justification::Center);
    empty.set_margin_top(48);
    stack.add_named(&empty, "empty");

    let grid = gtk::FlowBox::new();
    grid.set_selection_mode(gtk::SelectionMode::None);
    grid.set_homogeneous(true);
    grid.set_min_children_per_line(2);
    grid.set_max_children_per_line(5);
    grid.set_row_spacing(8);
    grid.set_column_spacing(8);
    grid.set_valign(gtk::Align::Start);
    stack.add_named(&grid, "grid");

    let list = gtk::ListBox::new();
    list.set_selection_mode(gtk::SelectionMode::None);
    // Same card as the Language list: rounded rows without separators.
    let frame = card(&list);
    frame.set_valign(gtk::Align::Start);
    stack.add_named(&frame, "list");
    body.pack_start(&stack, false, false, 0);

    let view = Rc::new(View {
        search,
        grid_button,
        stack,
        grid,
        list,
        empty,
        apps: RefCell::new(Vec::new()),
        visible: RefCell::new(Vec::new()),
        loaded: Cell::new(false),
    });

    {
        let view = view.clone();
        view.search
            .clone()
            .connect_search_changed(move |_| render(&view));
    }
    {
        let view = view.clone();
        view.grid_button
            .clone()
            .connect_toggled(move |button| {
                save_view_mode(&view_mode_file(), button.is_active());
                show_current(&view);
            });
    }
    {
        let view = view.clone();
        view.list.clone().connect_row_activated(move |list, row| {
            let app = usize::try_from(row.index())
                .ok()
                .and_then(|i| view.visible.borrow().get(i).cloned());
            if let Some(app) = app {
                open(&view, list, app);
            }
        });
    }
    // Rescan on every visit so installed and removed packages are picked up.
    body.connect_map(move |_| reload(&view));
}

fn view_mode_file() -> PathBuf {
    gtk::glib::user_config_dir().join("aurel-settings/advanced-view")
}

/// List view is the default, also when the file is missing or unreadable.
fn grid_was_last_used(file: &Path) -> bool {
    std::fs::read_to_string(file).is_ok_and(|mode| mode.trim() == "grid")
}

/// Remembering the view is a convenience, so a failed write is only logged.
fn save_view_mode(file: &Path, grid: bool) {
    let saved = file
        .parent()
        .map_or(Ok(()), std::fs::create_dir_all)
        .and_then(|()| std::fs::write(file, if grid { "grid" } else { "list" }));
    if let Err(error) = saved {
        eprintln!("Could not remember the Advanced view mode: {error}");
    }
}

fn reload(view: &Rc<View>) {
    let view = view.clone();
    spawn_async(discover, move |apps| {
        *view.apps.borrow_mut() = apps;
        view.loaded.set(true);
        render(&view);
    });
}

/// Rebuilds both presentations from the discovered apps and the search text.
fn render(view: &Rc<View>) {
    if !view.loaded.get() {
        return;
    }
    let query = view.search.text();
    let shown: Vec<SettingsApp> = view
        .apps
        .borrow()
        .iter()
        .filter(|app| app.matches(&query))
        .cloned()
        .collect();

    for child in view.grid.children() {
        view.grid.remove(&child);
    }
    for child in view.list.children() {
        view.list.remove(&child);
    }
    for app in &shown {
        view.grid.add(&tile(view, app));
        view.list.add(&row(app));
    }
    // The button inside each tile takes focus, not its FlowBox wrapper.
    for child in view.grid.children() {
        child.set_can_focus(false);
    }
    view.grid.show_all();
    view.list.show_all();

    view.empty.set_text(if view.apps.borrow().is_empty() {
        "No compatible XFCE settings applications were found.\nInstall XFCE settings packages to see them here."
    } else {
        "No settings applications match your search."
    });
    *view.visible.borrow_mut() = shown;
    show_current(view);
}

fn show_current(view: &View) {
    let name = if !view.loaded.get() || view.visible.borrow().is_empty() {
        "empty"
    } else if view.grid_button.is_active() {
        "grid"
    } else {
        "list"
    };
    view.stack.set_visible_child_name(name);
}

fn tile(view: &Rc<View>, app: &SettingsApp) -> gtk::Button {
    let content = gtk::Box::new(gtk::Orientation::Vertical, 6);
    content.pack_start(&app_icon(&app.icon, 48), false, false, 0);
    let name = tile_label(&app.name);
    name.style_context().add_class("row-title");
    content.pack_start(&name, false, false, 0);
    if !app.description.is_empty() {
        let description = tile_label(&app.description);
        description.style_context().add_class("muted");
        content.pack_start(&description, false, false, 0);
    }

    let button = gtk::Button::new();
    button.style_context().add_class("advanced-tile");
    button.set_tooltip_text(Some(&app.description).filter(|d| !d.is_empty()).map(|d| d.as_str()));
    button.add(&content);
    let view = view.clone();
    let app = app.clone();
    button.connect_clicked(move |button| open(&view, button, app.clone()));
    button
}

/// Centered label limited to two lines, so long text cannot widen the grid.
fn tile_label(text: &str) -> gtk::Label {
    let label = gtk::Label::new(Some(text));
    label.set_line_wrap(true);
    label.set_lines(2);
    label.set_ellipsize(gtk::pango::EllipsizeMode::End);
    label.set_justify(gtk::Justification::Center);
    label.set_width_chars(16);
    label.set_max_width_chars(16);
    label
}

/// Laid out like a Language row, with the application's icon in front.
fn row(app: &SettingsApp) -> gtk::ListBoxRow {
    let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
    text.set_valign(gtk::Align::Center);
    let name = gtk::Label::new(Some(&app.name));
    name.set_xalign(0.0);
    name.set_line_wrap(true);
    text.pack_start(&name, false, false, 0);
    if !app.description.is_empty() {
        text.pack_start(&dim_label(&app.description), false, false, 0);
    }

    let content = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    content.set_border_width(10);
    content.pack_start(&app_icon(&app.icon, 32), false, false, 0);
    content.pack_start(&text, true, true, 0);
    content.pack_end(
        &gtk::Image::from_icon_name(Some("go-next-symbolic"), gtk::IconSize::Menu),
        false,
        false,
        0,
    );

    let row = gtk::ListBoxRow::new();
    row.add(&content);
    row
}

fn app_icon(icon: &str, size: i32) -> gtk::Image {
    if Path::new(icon).is_absolute() {
        if let Ok(pixbuf) = gtk::gdk_pixbuf::Pixbuf::from_file_at_size(icon, size, size) {
            return gtk::Image::from_pixbuf(Some(&pixbuf));
        }
    }
    let known = gtk::IconTheme::default().is_some_and(|theme| theme.has_icon(icon));
    let name = if known { icon } else { DEFAULT_ICON };
    let image = gtk::Image::from_icon_name(Some(name), gtk::IconSize::Dialog);
    image.set_pixel_size(size);
    image
}

/// Launches in the background and reports failures without blocking the window.
fn open(view: &Rc<View>, source: &impl IsA<gtk::Widget>, app: SettingsApp) {
    let parent = source
        .toplevel()
        .and_then(|widget| widget.downcast::<gtk::Window>().ok());
    let view = view.clone();
    let name = app.name.clone();
    spawn_async(
        move || launch(&app),
        move |result| {
            let Err(error) = result else {
                return;
            };
            let detail = match error {
                LaunchError::Unavailable => {
                    reload(&view);
                    "It is no longer installed or cannot be executed.".to_owned()
                }
                LaunchError::Failed(message) => message,
            };
            let dialog = gtk::MessageDialog::new(
                parent.as_ref(),
                gtk::DialogFlags::MODAL | gtk::DialogFlags::DESTROY_WITH_PARENT,
                gtk::MessageType::Error,
                gtk::ButtonsType::Close,
                &format!("Could not open {name}"),
            );
            dialog.set_secondary_text(Some(&detail));
            dialog.connect_response(|dialog, _| dialog.close());
            dialog.show_all();
        },
    );
}
