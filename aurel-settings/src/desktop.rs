use crate::pages::desktop_config as config;
use crate::widgets::{dim_label, prevent_combo_wheel_change};
use gtk::gdk::prelude::GdkContextExt;
use gtk::prelude::*;
use std::cell::RefCell;
use std::cell::Cell;
use std::collections::BTreeSet;
use std::path::{Path, PathBuf};
use std::rc::Rc;

const IMAGE_STYLES: &[(&str, &str, i32)] = &[
    ("automatic", "Automatic", 4),
    ("centered", "Centered", 1),
    ("tiled", "Tiled", 2),
    ("stretched", "Stretched", 3),
    ("scaled", "Scaled", 4),
    ("zoomed", "Zoomed", 5),
];

const GRAVITIES: &[(&str, i32)] = &[
    ("Top to bottom, left to right", 0),
    ("Top to bottom, right to left", 2),
    ("Bottom to top, left to right", 1),
    ("Bottom to top, right to left", 3),
    ("Left to right, top to bottom", 4),
    ("Right to left, top to bottom", 6),
    ("Left to right, bottom to top", 5),
    ("Right to left, bottom to top", 7),
];

pub fn build(page_body: &gtk::Box, page_header: crate::widgets::PageHeader) {
    let body = gtk::Box::new(gtk::Orientation::Vertical, 6);
    let wallpaper_page = gtk::Box::new(gtk::Orientation::Vertical, 8);
    wallpaper_page.set_valign(gtk::Align::Start);
    wallpaper_page.set_vexpand(false);
    wallpaper_page.set_hexpand(true);
    let content_stack = gtk::Stack::new();
    content_stack.set_vhomogeneous(false);
    content_stack.add_named(&body, "main");
    content_stack.add_named(&wallpaper_page, "wallpapers");
    let monitors = config::monitors();
    let initial_monitor = monitors.first().map(|monitor| monitor.id.clone());
    let updating = Rc::new(Cell::new(true));

    section_heading(&body, "Background");
    let preview_card = card();
    let preview_overlay = gtk::Overlay::new();
    preview_overlay.set_hexpand(true);
    preview_overlay.set_vexpand(true);
    let current_preview = gtk::DrawingArea::new();
    current_preview.set_hexpand(true);
    current_preview.set_vexpand(true);
    let preview_pixbuf = Rc::new(RefCell::new(None::<gtk::gdk_pixbuf::Pixbuf>));
    let preview_style = Rc::new(Cell::new(4));
    {
        let preview_pixbuf = preview_pixbuf.clone();
        let preview_style = preview_style.clone();
        current_preview.connect_draw(move |area, context| {
            let width = area.allocated_width() as f64;
            let height = area.allocated_height() as f64;
            if let Some(image) = preview_pixbuf.borrow().as_ref() {
                draw_preview_pixbuf(context, width, height, image, 14.0, preview_style.get());
            } else if area.style_context().has_class("skeleton") {
                gtk::render_background(&area.style_context(), context, 0.0, 0.0, width, height);
            }
            gtk::glib::Propagation::Proceed
        });
    }
    preview_overlay.add(&current_preview);
    let empty_preview = gtk::Image::from_icon_name(
        Some("image-x-generic-symbolic"),
        gtk::IconSize::Dialog,
    );
    empty_preview.set_no_show_all(true);
    empty_preview.set_halign(gtk::Align::Center);
    empty_preview.set_valign(gtk::Align::Center);
    preview_overlay.add_overlay(&empty_preview);

    let preview_details = gtk::Box::new(gtk::Orientation::Vertical, 8);
    let current_title = gtk::Label::new(Some("Current wallpaper"));
    current_title.set_xalign(0.0);
    current_title.style_context().add_class("heading");
    let add_wallpaper = gtk::Button::with_label("Add Wallpaper");
    add_wallpaper.set_halign(gtk::Align::Start);
    preview_details.pack_start(&current_title, false, false, 0);
    preview_details.pack_start(&add_wallpaper, false, false, 0);
    preview_details.set_margin_start(12);
    preview_details.set_margin_end(12);
    preview_details.set_margin_top(12);
    preview_details.set_margin_bottom(12);
    let preview_controls = gtk::Frame::new(None);
    preview_controls.style_context().add_class("wallpaper-preview-controls");
    preview_controls.add(&preview_details);
    preview_controls.set_halign(gtk::Align::End);
    preview_controls.set_valign(gtk::Align::End);
    preview_controls.set_margin_end(14);
    preview_controls.set_margin_bottom(14);
    preview_overlay.add_overlay(&preview_controls);
    preview_card.add(&preview_overlay);
    let preview_aspect = gtk::AspectFrame::new(None, 0.5, 0.5, 16.0 / 9.0, false);
    preview_aspect.set_shadow_type(gtk::ShadowType::None);
    preview_aspect.set_hexpand(true);
    preview_aspect.set_size_request(-1, 450);
    preview_aspect.set_margin_bottom(24);
    preview_aspect.add(&preview_card);
    body.pack_start(&preview_aspect, false, false, 0);

    let gallery = gtk::FlowBox::new();
    gallery.style_context().add_class("wallpaper-gallery");
    gallery.set_selection_mode(gtk::SelectionMode::Single);
    gallery.set_min_children_per_line(2);
    gallery.set_max_children_per_line(6);
    gallery.set_row_spacing(8);
    gallery.set_column_spacing(8);
    gallery.set_homogeneous(true);
    gallery.set_valign(gtk::Align::Start);
    gallery.set_margin_top(12);
    gallery.set_margin_bottom(8);
    let gallery_more = gtk::FlowBox::new();
    gallery_more.style_context().add_class("wallpaper-gallery");
    gallery_more.set_selection_mode(gtk::SelectionMode::Single);
    gallery_more.set_min_children_per_line(2);
    gallery_more.set_max_children_per_line(6);
    gallery_more.set_row_spacing(8);
    gallery_more.set_column_spacing(8);
    gallery_more.set_homogeneous(true);
    gallery_more.set_valign(gtk::Align::Start);
    gallery_more.set_margin_top(0);
    gallery_more.set_margin_bottom(0);
    let folder_combo = crate::widgets::combo_box();
    let folder_combo_more = crate::widgets::combo_box();
    prevent_combo_wheel_change(&folder_combo);
    prevent_combo_wheel_change(&folder_combo_more);
    wallpaper_page.pack_start(
        &card_with_rows(vec![setting_row_widget("Wallpaper folder", &folder_combo_more)]),
        false,
        false,
        0,
    );
    wallpaper_page.pack_start(&gallery_more, false, false, 0);
    let view_more = gtk::Button::new();
    view_more.set_size_request(156, 128);
    view_more.style_context().add_class("appearance-theme-card");
    let view_more_content = gtk::Box::new(gtk::Orientation::Vertical, 10);
    view_more_content.set_valign(gtk::Align::Center);
    view_more_content.pack_start(
        &gtk::Image::from_icon_name(Some("view-grid-symbolic"), gtk::IconSize::Dialog),
        false,
        false,
        0,
    );
    view_more_content.pack_start(&gtk::Label::new(Some("View more")), false, false, 0);
    view_more.add(&view_more_content);
    let monitor_combo = crate::widgets::combo_box();
    prevent_combo_wheel_change(&monitor_combo);
    for monitor in &monitors {
        monitor_combo.append(Some(&monitor.id), &monitor.label);
    }
    if let Some(id) = initial_monitor.as_deref() {
        monitor_combo.set_active_id(Some(id));
    }
    let style_combo = crate::widgets::combo_box();
    prevent_combo_wheel_change(&style_combo);
    for (id, title, _) in IMAGE_STYLES {
        style_combo.append(Some(id), title);
    }
    let mode_rows = vec![
        setting_row_widget("Wallpaper display mode", &style_combo),
        setting_row_widget("Monitor", &monitor_combo),
    ];
    add_card_rows(&body, mode_rows);
    section_heading(&body, "Wallpaper");
    add_card_rows(
        &body,
        vec![setting_row_widget("Wallpaper folder", &folder_combo)],
    );
    body.pack_start(&gallery, false, false, 0);

    let status = dim_label("");
    status.set_line_wrap(true);
    status.set_margin_top(6);
    status.set_margin_bottom(4);
    body.pack_start(&status, false, false, 0);
    let available = config::check().is_ok();
    if let Err(error) = config::check() {
        status.set_text(&error);
        status.show();
    } else if monitors.is_empty() {
        status.set_text("No active XFCE monitor was detected; wallpaper controls are unavailable.");
        status.show();
    }
    monitor_combo.set_sensitive(available && !monitors.is_empty());
    style_combo.set_sensitive(available && !monitors.is_empty());
    add_wallpaper.set_sensitive(available && !monitors.is_empty());
    gallery.set_sensitive(available && !monitors.is_empty());

    let workspace = config::active_workspace();
    let initial_wallpaper = initial_monitor
        .as_deref()
        .and_then(|monitor| config::wallpaper(monitor, workspace).ok().flatten());
    let wallpaper_paths = Rc::new(RefCell::new(discover_wallpapers(initial_wallpaper.as_deref())));
    let selected_wallpaper = Rc::new(RefCell::new(initial_wallpaper));
    let folders = wallpaper_folders(&wallpaper_paths.borrow());
    let selected_folder = Rc::new(RefCell::new(
        selected_wallpaper
            .borrow()
            .as_deref()
            .and_then(Path::parent)
            .filter(|folder| folders.iter().any(|candidate| candidate == *folder))
            .map(Path::to_path_buf)
            .or_else(|| folders.first().cloned()),
    ));
    let available_folders = Rc::new(RefCell::new(folders));
    let folders_available = available && !monitors.is_empty();
    populate_folder_combo(&folder_combo, &available_folders.borrow(), selected_folder.borrow().as_deref());
    populate_folder_combo(
        &folder_combo_more,
        &available_folders.borrow(),
        selected_folder.borrow().as_deref(),
    );
    folder_combo.set_sensitive(folders_available && !available_folders.borrow().is_empty());
    folder_combo_more.set_sensitive(folders_available && !available_folders.borrow().is_empty());
    let preview_ready = Rc::new(Cell::new(false));
    let full_gallery_ready = Rc::new(Cell::new(false));

    let refresh_background = {
        let monitor_combo = monitor_combo.clone();
        let style_combo = style_combo.clone();
        let current_preview = current_preview.clone();
        let preview_pixbuf = preview_pixbuf.clone();
        let preview_style = preview_style.clone();
        let empty_preview = empty_preview.clone();
        let gallery = gallery.clone();
        let gallery_more = gallery_more.clone();
        let view_more = view_more.clone();
        let wallpaper_paths = wallpaper_paths.clone();
        let selected_wallpaper = selected_wallpaper.clone();
        let selected_folder = selected_folder.clone();
        let available_folders = available_folders.clone();
        let folder_combo = folder_combo.clone();
        let folder_combo_more = folder_combo_more.clone();
        let folders_available = folders_available;
        let preview_ready = preview_ready.clone();
        let full_gallery_ready = full_gallery_ready.clone();
        let status = status.clone();
        let updating = updating.clone();
        move || {
            updating.set(true);
            let workspace = config::active_workspace();
            if let Some(monitor) = monitor_combo.active_id().map(|id| id.to_string()) {
                match config::wallpaper(&monitor, workspace) {
                    Ok(path) => show_wallpaper(
                        &current_preview,
                        &preview_pixbuf,
                        &empty_preview,
                        path.as_deref(),
                    ),
                    Err(error) => set_status(&status, Some(&error)),
                }
                match config::image_style(&monitor, workspace) {
                    Ok(value) => {
                        let id = IMAGE_STYLES
                            .iter()
                            .rev()
                            .find(|(_, _, style)| *style == value)
                            .map(|(id, _, _)| *id)
                            .unwrap_or("zoomed");
                        style_combo.set_active_id(Some(id));
                        preview_style.set(value);
                        current_preview.queue_draw();
                    }
                    Err(error) => set_status(&status, Some(&error)),
                }
                let wallpaper = config::wallpaper(&monitor, workspace).ok().flatten();
                *selected_wallpaper.borrow_mut() = wallpaper.clone();
                let mut paths_changed = false;
                if let Some(path) = wallpaper.as_ref().filter(|path| path.is_file()) {
                    let mut paths = wallpaper_paths.borrow_mut();
                    if !paths.contains(path) {
                        paths.push(path.clone());
                        paths_changed = true;
                    }
                }
                let folders = wallpaper_folders(&wallpaper_paths.borrow());
                let folders_changed = *available_folders.borrow() != folders;
                folder_combo.set_sensitive(folders_available && !folders.is_empty());
                folder_combo_more.set_sensitive(folders_available && !folders.is_empty());
                if folders_changed {
                    *available_folders.borrow_mut() = folders.clone();
                    populate_folder_combo(
                        &folder_combo,
                        &folders,
                        selected_folder.borrow().as_deref(),
                    );
                    populate_folder_combo(
                        &folder_combo_more,
                        &folders,
                        selected_folder.borrow().as_deref(),
                    );
                }
                let next_folder = wallpaper
                    .as_deref()
                    .and_then(Path::parent)
                    .filter(|folder| folders.iter().any(|candidate| candidate == *folder))
                    .map(Path::to_path_buf)
                    .or_else(|| {
                        selected_folder
                            .borrow()
                            .as_ref()
                            .filter(|folder| folders.iter().any(|candidate| candidate == *folder))
                            .cloned()
                    })
                    .or_else(|| folders.first().cloned());
                let folder_changed = *selected_folder.borrow() != next_folder;
                *selected_folder.borrow_mut() = next_folder.clone();
                if let Some(folder) = next_folder.as_ref() {
                    let id = folder.to_string_lossy();
                    folder_combo.set_active_id(Some(id.as_ref()));
                    folder_combo_more.set_active_id(Some(id.as_ref()));
                }
                if !preview_ready.get() || folder_changed || paths_changed {
                    let visible_paths = filtered_wallpapers(
                        &wallpaper_paths.borrow(),
                        selected_folder.borrow().as_deref(),
                    );
                    rebuild_gallery(
                        &gallery,
                        &visible_paths,
                        wallpaper.as_deref(),
                        7,
                        Some(&view_more),
                    );
                    preview_ready.set(true);
                }
                select_gallery_path(&gallery, wallpaper.as_deref());
                if full_gallery_ready.get() {
                    if folder_changed || paths_changed || folders_changed {
                        let visible_paths = filtered_wallpapers(
                            &wallpaper_paths.borrow(),
                            selected_folder.borrow().as_deref(),
                        );
                        rebuild_gallery(
                            &gallery_more,
                            &visible_paths,
                            wallpaper.as_deref(),
                            usize::MAX,
                            None,
                        );
                    } else {
                        select_gallery_path(&gallery_more, wallpaper.as_deref());
                    }
                }
            } else {
                show_wallpaper(&current_preview, &preview_pixbuf, &empty_preview, None);
                *selected_wallpaper.borrow_mut() = None;
            }
            updating.set(false);
        }
    };
    refresh_background();
    {
        let stack = content_stack.clone();
        let header = page_header.clone();
        let page_body = page_body.clone();
        let gallery_more = gallery_more.clone();
        let wallpaper_paths = wallpaper_paths.clone();
        let selected_wallpaper = selected_wallpaper.clone();
        let selected_folder = selected_folder.clone();
        let full_gallery_ready = full_gallery_ready.clone();
        view_more.connect_clicked(move |_| {
            if !full_gallery_ready.get() {
                let visible_paths = filtered_wallpapers(
                    &wallpaper_paths.borrow(),
                    selected_folder.borrow().as_deref(),
                );
                rebuild_gallery(
                    &gallery_more,
                    &visible_paths,
                    selected_wallpaper.borrow().as_deref(),
                    usize::MAX,
                    None,
                );
                full_gallery_ready.set(true);
            }
            let back_stack = stack.clone();
            header.show_subpage("Wallpapers", Rc::new(move || back_stack.set_visible_child_name("main")));
            stack.set_visible_child_name("wallpapers");
            if let Some(scrolled) = page_body
                .ancestor(gtk::ScrolledWindow::static_type())
                .and_then(|widget| widget.downcast::<gtk::ScrolledWindow>().ok())
            {
                let adjustment = scrolled.vadjustment();
                adjustment.set_value(adjustment.lower());
                let scrolled_after_layout = scrolled.clone();
                gtk::glib::idle_add_local_once(move || {
                    let adjustment = scrolled_after_layout.vadjustment();
                    adjustment.set_value(adjustment.lower());
                });
            }
        });
    }
    connect_folder_selector(
        &folder_combo,
        &folder_combo_more,
        &gallery,
        &gallery_more,
        &view_more,
        wallpaper_paths.clone(),
        selected_wallpaper.clone(),
        selected_folder.clone(),
        preview_ready.clone(),
        full_gallery_ready.clone(),
        updating.clone(),
    );
    connect_folder_selector(
        &folder_combo_more,
        &folder_combo,
        &gallery,
        &gallery_more,
        &view_more,
        wallpaper_paths.clone(),
        selected_wallpaper.clone(),
        selected_folder.clone(),
        preview_ready.clone(),
        full_gallery_ready.clone(),
        updating.clone(),
    );
    {
        let refresh = refresh_background.clone();
        monitor_combo.connect_changed(move |_| refresh());
    }
    {
        let status = status.clone();
        let monitor_combo = monitor_combo.clone();
        let style_combo = style_combo.clone();
        let current_preview = current_preview.clone();
        let preview_style = preview_style.clone();
        let updating = updating.clone();
        style_combo.connect_changed(move |combo| {
            if updating.get() {
                return;
            }
            let (Some(monitor), Some(id)) = (
                monitor_combo.active_id().map(|id| id.to_string()),
                combo.active_id().map(|id| id.to_string()),
            ) else {
                return;
            };
            let Some((_, _, style)) = IMAGE_STYLES.iter().find(|(item_id, _, _)| *item_id == id) else {
                return;
            };
            match config::set_image_style(&monitor, config::active_workspace(), *style) {
                Ok(()) => {
                    preview_style.set(*style);
                    current_preview.queue_draw();
                    set_status(&status, None);
                }
                Err(error) => set_status(&status, Some(&error)),
            }
        });
    }
    {
        let body = body.clone();
        let monitor_combo = monitor_combo.clone();
        let refresh = refresh_background.clone();
        let status = status.clone();
        add_wallpaper.connect_clicked(move |_| {
            let parent = body.toplevel().and_then(|widget| widget.downcast::<gtk::Window>().ok());
            let dialog = gtk::FileChooserDialog::with_buttons(
                Some("Choose a wallpaper"),
                parent.as_ref(),
                gtk::FileChooserAction::Open,
                &[("Cancel", gtk::ResponseType::Cancel), ("Open", gtk::ResponseType::Accept)],
            );
            let filter = gtk::FileFilter::new();
            filter.set_name(Some("Images"));
            filter.add_pixbuf_formats();
            dialog.add_filter(filter);
            let response = dialog.run();
            let selected_file = (response == gtk::ResponseType::Accept)
                .then(|| dialog.filename())
                .flatten();
            dialog.hide();
            drop(dialog);
            if let (Some(file), Some(monitor)) = (
                selected_file,
                monitor_combo.active_id().map(|id| id.to_string()),
            ) {
                if !is_readable_image(&file) {
                    set_status(&status, Some("That file is not a readable image."));
                } else {
                    match config::set_wallpaper(
                        &monitor,
                        config::active_workspace(),
                        &file.to_string_lossy(),
                    ) {
                        Ok(()) => {
                            set_status(&status, None);
                            refresh();
                        }
                        Err(error) => set_status(&status, Some(&error)),
                    }
                }
            }
        });
    }
    {
        let monitor_combo = monitor_combo.clone();
        let status = status.clone();
        let refresh = refresh_background.clone();
        let updating = updating.clone();
        gallery.connect_selected_children_changed(move |flow| {
            if updating.get() {
                return;
            }
            let Some(monitor) = monitor_combo.active_id().map(|id| id.to_string()) else {
                return;
            };
            let Some(button) = flow
                .selected_children()
                .first()
                .and_then(|child| child.child())
                .and_then(|child| child.downcast::<gtk::Box>().ok())
            else {
                return;
            };
            let path = button.widget_name();
            if path.is_empty() {
                return;
            }
            match config::set_wallpaper(&monitor, config::active_workspace(), &path) {
                Ok(()) => {
                    set_status(&status, None);
                    let refresh = refresh.clone();
                    gtk::glib::idle_add_local_once(move || refresh());
                }
                Err(error) => set_status(&status, Some(&error)),
            }
        });
    }
    {
        let monitor_combo = monitor_combo.clone();
        let status = status.clone();
        let refresh = refresh_background.clone();
        let updating = updating.clone();
        gallery_more.connect_selected_children_changed(move |flow| {
            if updating.get() { return; }
            let Some(monitor) = monitor_combo.active_id().map(|id| id.to_string()) else { return };
            let Some(path) = flow.selected_children().first().and_then(|child| child.child()).map(|child| child.widget_name()) else { return };
            if path.is_empty() { return; }
            match config::set_wallpaper(&monitor, config::active_workspace(), &path) {
                Ok(()) => { set_status(&status, None); let refresh = refresh.clone(); gtk::glib::idle_add_local_once(move || refresh()); }
                Err(error) => set_status(&status, Some(&error)),
            }
        });
    }

    section_heading(&body, "Desktop Icons");
    let visibility = gtk::Switch::new();
    visibility.set_halign(gtk::Align::End);
    visibility.set_valign(gtk::Align::Center);
    let initial_icon_style = config::icon_style().unwrap_or(2);
    let last_visible_icon_style = Rc::new(Cell::new(if initial_icon_style == 1 { 1 } else { 2 }));
    visibility.set_active(initial_icon_style != 0);
    let visibility_row = setting_row_widget("Show desktop icons", &visibility);
    add_card_rows(&body, vec![visibility_row]);

    section_heading(&body, "Default Icons");
    let defaults = [
        ("Home", "show-home"),
        ("File System", "show-filesystem"),
        ("Trash", "show-trash"),
        ("Removable devices", "show-device-removable"),
    ];
    let mut default_rows = Vec::new();
    let mut default_switches = Vec::new();
    for (title, key) in defaults {
        let switch = gtk::Switch::new();
        switch.set_halign(gtk::Align::End);
        switch.set_valign(gtk::Align::Center);
        switch.set_active(config::special_icon(key).unwrap_or(true));
        default_rows.push(setting_row_widget(title, &switch));
        default_switches.push((switch, key));
    }
    let default_card = add_card_rows(&body, default_rows);

    section_heading(&body, "Icon Appearance");
    let icon_size = gtk::Scale::with_range(gtk::Orientation::Horizontal, 16.0, 192.0, 1.0);
    crate::widgets::ignore_scroll(&icon_size);
    icon_size.set_digits(0);
    icon_size.set_value(config::icon_size().unwrap_or(48) as f64);
    icon_size.set_value_pos(gtk::PositionType::Right);
    icon_size.set_hexpand(false);
    icon_size.set_size_request(220, -1);
    let label_size = gtk::Scale::with_range(gtk::Orientation::Horizontal, 2.0, 144.0, 1.0);
    crate::widgets::ignore_scroll(&label_size);
    label_size.set_digits(0);
    label_size.set_value(config::label_size().unwrap_or(12).clamp(2, 144) as f64);
    label_size.set_value_pos(gtk::PositionType::Right);
    label_size.set_size_request(220, -1);
    let custom_label_size = gtk::Switch::new();
    custom_label_size.set_halign(gtk::Align::End);
    custom_label_size.set_valign(gtk::Align::Center);
    custom_label_size.set_active(config::custom_label_size().unwrap_or(false));
    label_size.set_sensitive(custom_label_size.is_active());
    let gravity = crate::widgets::combo_box();
    prevent_combo_wheel_change(&gravity);
    for (label, value) in GRAVITIES {
        gravity.append(Some(&value.to_string()), label);
    }
    let current_gravity = config::icon_gravity().unwrap_or(0).clamp(0, 7);
    gravity.set_active_id(Some(&current_gravity.to_string()));
    let appearance_card = add_card_rows(
        &body,
        vec![
            setting_row_widget("Icon size", &icon_size),
            setting_row_widget("Custom label text size", &custom_label_size),
            setting_row_widget("Label text size", &label_size),
            setting_row_widget("Icon arrangement", &gravity),
        ],
    );

    if !available {
        visibility.set_sensitive(false);
        custom_label_size.set_sensitive(false);
    }
    default_card.set_sensitive(available && initial_icon_style != 0);
    appearance_card.set_sensitive(available && initial_icon_style != 0);
    {
        let status = status.clone();
        let last_visible_icon_style = last_visible_icon_style.clone();
        let default_card = default_card.clone();
        let appearance_card = appearance_card.clone();
        visibility.connect_active_notify(move |switch| {
            if updating.get() {
                return;
            }
            default_card.set_sensitive(switch.is_active());
            appearance_card.set_sensitive(switch.is_active());
            if !switch.is_active() {
                if let Ok(style) = config::icon_style() {
                    if style > 0 {
                        last_visible_icon_style.set(style);
                    }
                }
            }
            let style = if switch.is_active() {
                last_visible_icon_style.get()
            } else {
                0
            };
            match config::set_icon_style(style) {
                Ok(()) => set_status(&status, None),
                Err(error) => set_status(&status, Some(&error)),
            }
        });
    }
    for (switch, key) in default_switches {
        let status = status.clone();
        switch.connect_active_notify(move |switch| {
            match config::set_special_icon(key, switch.is_active()) {
                Ok(()) => set_status(&status, None),
                Err(error) => set_status(&status, Some(&error)),
            }
        });
    }
    {
        let status = status.clone();
        icon_size.connect_value_changed(move |scale| match config::set_icon_size(scale.value() as i32) {
            Ok(()) => set_status(&status, None),
            Err(error) => set_status(&status, Some(&error)),
        });
    }
    {
        let status = status.clone();
        let custom_label_size = custom_label_size.clone();
        let label_size = label_size.clone();
        custom_label_size.connect_active_notify(move |switch| {
            label_size.set_sensitive(switch.is_active());
            match config::set_custom_label_size(switch.is_active()) {
                Ok(()) => set_status(&status, None),
                Err(error) => set_status(&status, Some(&error)),
            }
        });
    }
    {
        let status = status.clone();
        label_size.connect_value_changed(move |scale| match config::set_label_size(scale.value() as i32) {
            Ok(()) => set_status(&status, None),
            Err(error) => set_status(&status, Some(&error)),
        });
    }
    {
        let status = status.clone();
        gravity.connect_changed(move |combo| {
            let Some(value) = combo.active_id().and_then(|id| id.parse::<i32>().ok()) else {
                return;
            };
            match config::set_icon_gravity(value) {
                Ok(()) => {
                    let dialog = gtk::MessageDialog::builder()
                        .modal(true)
                        .buttons(gtk::ButtonsType::YesNo)
                        .message_type(gtk::MessageType::Question)
                        .text("Rearrange existing desktop icons to match this arrangement?")
                        .build();
                    if let Some(parent) = status
                        .toplevel()
                        .and_then(|widget| widget.downcast::<gtk::Window>().ok())
                    {
                        dialog.set_transient_for(Some(&parent));
                    }
                    let response = dialog.run();
                    dialog.hide();
                    drop(dialog);
                    if response == gtk::ResponseType::Yes {
                        match std::process::Command::new("xfdesktop").arg("--arrange").spawn() {
                            Ok(_) => set_status(&status, None),
                            Err(error) => set_status(
                                &status,
                                Some(&format!("Could not arrange desktop icons: {error}")),
                            ),
                        }
                    } else {
                        set_status(&status, None);
                    }
                }
                Err(error) => set_status(&status, Some(&error)),
            }
        });
    }
    page_body.pack_start(&content_stack, true, true, 0);
}

fn section_heading(body: &gtk::Box, title: &str) {
    let label = gtk::Label::new(None);
    label.set_markup(&format!("<b>{}</b>", gtk::glib::markup_escape_text(title)));
    label.set_xalign(0.0);
    label.set_margin_top(18);
    body.pack_start(&label, false, false, 0);
}

fn card() -> gtk::Frame {
    let frame = gtk::Frame::new(None);
    frame.style_context().add_class("appearance-card");
    frame
}

fn add_card_rows(body: &gtk::Box, rows: Vec<gtk::ListBoxRow>) -> gtk::Frame {
    let frame = card_with_rows(rows);
    body.pack_start(&frame, false, false, 0);
    frame
}

fn card_with_rows(rows: Vec<gtk::ListBoxRow>) -> gtk::Frame {
    let frame = card();
    let list = gtk::ListBox::new();
    list.set_selection_mode(gtk::SelectionMode::None);
    list.set_margin_start(4);
    list.set_margin_end(4);
    list.set_margin_top(4);
    list.set_margin_bottom(4);
    for row in rows {
        list.add(&row);
    }
    frame.add(&list);
    frame
}

fn setting_row_widget<W: IsA<gtk::Widget>>(title: &str, control: &W) -> gtk::ListBoxRow {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let content = gtk::Box::new(gtk::Orientation::Horizontal, 16);
    content.set_margin_start(14);
    content.set_margin_end(14);
    content.set_margin_top(9);
    content.set_margin_bottom(9);
    let label = gtk::Label::new(Some(title));
    label.set_xalign(0.0);
    content.pack_start(&label, true, true, 0);
    content.pack_end(control, false, false, 0);
    row.add(&content);
    row
}

fn set_status(label: &gtk::Label, message: Option<&str>) {
    if let Some(message) = message {
        label.set_text(message);
        label.show();
    } else {
        label.set_text("");
        label.hide();
    }
}

fn show_wallpaper(
    area: &gtk::DrawingArea,
    preview: &Rc<RefCell<Option<gtk::gdk_pixbuf::Pixbuf>>>,
    fallback: &gtk::Image,
    path: Option<&Path>,
) {
    let file = path.filter(|path| path.is_file()).map(Path::to_path_buf);
    // The widget name records which image was last asked for.
    let key = file.as_ref().map(|file| file.to_string_lossy().into_owned()).unwrap_or_default();
    if !key.is_empty() && area.widget_name() == key.as_str() {
        return;
    }
    area.set_widget_name(&key);
    let Some(file) = file else {
        *preview.borrow_mut() = None;
        area.style_context().remove_class("skeleton");
        show_fallback(fallback, path.is_some());
        area.queue_draw();
        return;
    };
    fallback.hide();
    // A previous image stays visible while the next one loads.
    if preview.borrow().is_none() {
        area.style_context().add_class("skeleton");
    }
    let (area, preview, fallback) = (area.clone(), preview.clone(), fallback.clone());
    crate::widgets::load_image(&file, 1920, 1920, move |image| {
        if area.widget_name() != key.as_str() {
            return;
        }
        if image.is_none() {
            show_fallback(&fallback, true);
        }
        *preview.borrow_mut() = image;
        area.style_context().remove_class("skeleton");
        area.queue_draw();
    });
}

fn show_fallback(fallback: &gtk::Image, missing: bool) {
    fallback.set_from_icon_name(
        Some(if missing {
            "image-missing-symbolic"
        } else {
            "image-x-generic-symbolic"
        }),
        gtk::IconSize::Dialog,
    );
    fallback.show();
}

fn rounded_preview_rectangle(
    context: &gtk::cairo::Context,
    width: f64,
    height: f64,
    radius: f64,
) {
    use std::f64::consts::FRAC_PI_2;
    let radius = radius.min(width.min(height) / 2.0);

    context.new_sub_path();
    context.arc(width - radius, height - radius, radius, 0.0, FRAC_PI_2);
    context.arc(radius, height - radius, radius, FRAC_PI_2, 2.0 * FRAC_PI_2);
    context.arc(radius, radius, radius, 2.0 * FRAC_PI_2, 3.0 * FRAC_PI_2);
    context.arc(
        width - radius,
        radius,
        radius,
        3.0 * FRAC_PI_2,
        2.0 * std::f64::consts::PI,
    );
    context.close_path();
}

fn draw_preview_pixbuf(
    context: &gtk::cairo::Context,
    width: f64,
    height: f64,
    image: &gtk::gdk_pixbuf::Pixbuf,
    radius: f64,
    style: i32,
) {
    let image_width = image.width() as f64;
    let image_height = image.height() as f64;
    if width <= 0.0 || height <= 0.0 || image_width <= 0.0 || image_height <= 0.0 {
        return;
    }

    let _ = context.save();
    rounded_preview_rectangle(context, width, height, radius);
    context.clip();

    match style {
        // Centered
        1 => {
            let offset_x = (width - image_width) / 2.0;
            let offset_y = (height - image_height) / 2.0;
            context.set_source_pixbuf(image, offset_x, offset_y);
            let _ = context.paint();
        }
        // Tiled
        2 => {
            let scale = 0.5_f64.min((width / 2.0) / image_width).min((height / 2.0) / image_height);
            let _ = context.scale(scale, scale);
            context.set_source_pixbuf(image, 0.0, 0.0);
            context.source().set_extend(gtk::cairo::Extend::Repeat);
            let _ = context.paint();
        }
        // Stretched
        3 => {
            context.scale(width / image_width, height / image_height);
            context.set_source_pixbuf(image, 0.0, 0.0);
            let _ = context.paint();
        }
        // Scaled / Automatic (fit inside bounds)
        4 => {
            let scale = (width / image_width).min(height / image_height);
            let scaled_width = image_width * scale;
            let scaled_height = image_height * scale;
            context.translate(
                (width - scaled_width) / 2.0,
                (height - scaled_height) / 2.0,
            );
            context.scale(scale, scale);
            context.set_source_pixbuf(image, 0.0, 0.0);
            let _ = context.paint();
        }
        // Zoomed (cover bounds)
        _ => {
            let scale = (width / image_width).max(height / image_height);
            let scaled_width = image_width * scale;
            let scaled_height = image_height * scale;
            context.translate(
                (width - scaled_width) / 2.0,
                (height - scaled_height) / 2.0,
            );
            context.scale(scale, scale);
            context.set_source_pixbuf(image, 0.0, 0.0);
            let _ = context.paint();
        }
    }

    let _ = context.restore();
}

fn draw_cover_pixbuf(
    context: &gtk::cairo::Context,
    width: f64,
    height: f64,
    image: &gtk::gdk_pixbuf::Pixbuf,
    radius: f64,
) {
    if width <= 0.0 || height <= 0.0 {
        return;
    }
    let scale = (width / image.width() as f64).max(height / image.height() as f64);
    let scaled_width = image.width() as f64 * scale;
    let scaled_height = image.height() as f64 * scale;
    let _ = context.save();
    rounded_preview_rectangle(context, width, height, radius);
    context.clip();
    context.translate(
        (width - scaled_width) / 2.0,
        (height - scaled_height) / 2.0,
    );
    context.scale(scale, scale);
    context.set_source_pixbuf(image, 0.0, 0.0);
    let _ = context.paint();
    let _ = context.restore();
}

fn rebuild_gallery(
    flow: &gtk::FlowBox,
    paths: &[PathBuf],
    selected: Option<&Path>,
    limit: usize,
    more_button: Option<&gtk::Button>,
) {
    let more_child = more_button.and_then(|button| {
        button
            .parent()
            .and_then(|parent| parent.downcast::<gtk::FlowBoxChild>().ok())
    });
    for child in flow.children() {
        if let Some(more_child) = more_child.as_ref() {
            let more_widget: gtk::Widget = more_child.clone().upcast();
            if child == more_widget {
                continue;
            }
        }
        flow.remove(&child);
    }
    for path in paths.iter().take(limit) {
        let content = gtk::Box::new(gtk::Orientation::Vertical, 6);
        content.set_widget_name(&path.to_string_lossy());
        content.set_size_request(156, 128);
        content.set_halign(gtk::Align::Fill);
        content.set_valign(gtk::Align::Fill);
        content.style_context().add_class("wallpaper-gallery-card");
        content.style_context().add_class("skeleton");
        let image = Rc::new(RefCell::new(None::<gtk::gdk_pixbuf::Pixbuf>));
        let image_area = gtk::DrawingArea::new();
        image_area.set_hexpand(true);
        image_area.set_vexpand(true);
        {
            let image = image.clone();
            image_area.connect_draw(move |area, context| {
                if let Some(pixbuf) = image.borrow().as_ref() {
                    draw_cover_pixbuf(
                        context,
                        area.allocated_width() as f64,
                        area.allocated_height() as f64,
                        pixbuf,
                        12.0,
                    );
                }
                gtk::glib::Propagation::Proceed
            });
        }
        content.pack_start(&image_area, true, true, 0);
        let position = more_child
            .as_ref()
            .map(|child| child.index())
            .unwrap_or(-1);
        flow.insert(&content, position);
        let card = content.clone();
        crate::widgets::load_image(path, 256, 256, move |pixbuf| {
            card.style_context().remove_class("skeleton");
            if pixbuf.is_some() {
                *image.borrow_mut() = pixbuf;
                card.queue_draw();
            } else if let Some(child) = card.parent() {
                // Unreadable files are dropped from the gallery.
                child.set_no_show_all(true);
                child.hide();
            }
        });
    }
    if let Some(more_button) = more_button.filter(|_| more_child.is_none()) {
        flow.insert(more_button, -1);
    }
    flow.show_all();
    select_gallery_path(flow, selected);
}

fn wallpaper_folders(paths: &[PathBuf]) -> Vec<PathBuf> {
    let mut folders_with_images = BTreeSet::new();
    for path in paths {
        if !path.is_file() {
            continue;
        }
        let Some(folder) = path.parent() else {
            continue;
        };
        if folders_with_images.contains(folder) {
            continue;
        }
        if is_readable_image(path) {
            folders_with_images.insert(folder.to_path_buf());
        }
    }
    folders_with_images.into_iter().collect()
}

fn filtered_wallpapers(paths: &[PathBuf], folder: Option<&Path>) -> Vec<PathBuf> {
    paths
        .iter()
        .filter(|path| path.parent() == folder)
        .cloned()
        .collect()
}

fn populate_folder_combo(combo: &gtk::ComboBoxText, folders: &[PathBuf], selected: Option<&Path>) {
    combo.remove_all();
    for folder in folders {
        let id = folder.to_string_lossy();
        combo.append(Some(id.as_ref()), id.as_ref());
    }
    if let Some(folder) = selected {
        let id = folder.to_string_lossy();
        combo.set_active_id(Some(id.as_ref()));
    } else if !folders.is_empty() {
        combo.set_active(Some(0));
    }
}

fn connect_folder_selector(
    combo: &gtk::ComboBoxText,
    other_combo: &gtk::ComboBoxText,
    gallery: &gtk::FlowBox,
    gallery_more: &gtk::FlowBox,
    view_more: &gtk::Button,
    wallpaper_paths: Rc<RefCell<Vec<PathBuf>>>,
    selected_wallpaper: Rc<RefCell<Option<PathBuf>>>,
    selected_folder: Rc<RefCell<Option<PathBuf>>>,
    preview_ready: Rc<Cell<bool>>,
    full_gallery_ready: Rc<Cell<bool>>,
    updating: Rc<Cell<bool>>,
) {
    let gallery = gallery.clone();
    let gallery_more = gallery_more.clone();
    let view_more = view_more.clone();
    let other_combo = other_combo.clone();
    combo.connect_changed(move |combo| {
        if updating.get() {
            return;
        }
        let Some(folder) = combo.active_id().map(|id| PathBuf::from(id.as_str())) else {
            return;
        };
        if selected_folder.borrow().as_ref() == Some(&folder) {
            return;
        }
        updating.set(true);
        *selected_folder.borrow_mut() = Some(folder.clone());
        let id = folder.to_string_lossy();
        other_combo.set_active_id(Some(id.as_ref()));
        let paths = filtered_wallpapers(&wallpaper_paths.borrow(), Some(&folder));
        let selected = selected_wallpaper.borrow().clone();
        let selected = selected.as_deref().filter(|path| path.parent() == Some(folder.as_path()));
        if preview_ready.get() {
            rebuild_gallery(&gallery, &paths, selected, 7, Some(&view_more));
        }
        if full_gallery_ready.get() {
            rebuild_gallery(&gallery_more, &paths, selected, usize::MAX, None);
        }
        updating.set(false);
    });
}

fn select_gallery_path(flow: &gtk::FlowBox, selected: Option<&Path>) {
    for child in flow.selected_children() {
        flow.unselect_child(&child);
    }
    for child in flow.children() {
        let Ok(flow_child) = child.downcast::<gtk::FlowBoxChild>() else { continue };
        let Some(content) = flow_child.child() else { continue };
        content.style_context().remove_class("selected");
        let Some(selected) = selected else { continue };
        if content.widget_name().as_str() == selected.to_string_lossy().as_ref() {
            flow.select_child(&flow_child);
            content.style_context().add_class("selected");
        }
    }
}

fn discover_wallpapers(current: Option<&Path>) -> Vec<PathBuf> {
    let mut directories = vec![
        PathBuf::from("/usr/share/backgrounds"),
        PathBuf::from("/usr/share/xfce4/backdrops"),
    ];
    if let Some(home) = std::env::var_os("HOME").map(PathBuf::from) {
        directories.push(home.join("Pictures"));
        directories.push(home.join("Pictures/Wallpapers"));
    }
    if let Some(data_home) = std::env::var_os("XDG_DATA_HOME").map(PathBuf::from) {
        directories.push(data_home.join("backgrounds"));
    }
    if let Some(parent) = current.and_then(Path::parent) {
        directories.push(parent.to_path_buf());
    }

    let mut seen = BTreeSet::new();
    let mut files = Vec::new();
    for directory in directories {
        collect_images(&directory, 0, &mut seen, &mut files);
    }
    if let Some(current) = current.filter(|path| path.is_file()) {
        if seen.insert(current.to_path_buf()) {
            files.push(current.to_path_buf());
        }
    }
    files.sort_by(|left, right| left.file_name().cmp(&right.file_name()));
    files
}

fn collect_images(directory: &Path, depth: usize, seen: &mut BTreeSet<PathBuf>, files: &mut Vec<PathBuf>) {
    if depth > 2 || files.len() >= 240 {
        return;
    }
    let Ok(entries) = std::fs::read_dir(directory) else { return };
    for entry in entries.flatten() {
        let path = entry.path();
        let Ok(kind) = entry.file_type() else { continue };
        if kind.is_dir() {
            collect_images(&path, depth + 1, seen, files);
        } else if kind.is_file() && is_image_name(&path) && seen.insert(path.clone()) {
            files.push(path);
            if files.len() >= 240 {
                return;
            }
        }
    }
}

fn is_image_name(path: &Path) -> bool {
    matches!(
        path.extension().and_then(|ext| ext.to_str()).map(str::to_ascii_lowercase).as_deref(),
        Some("png" | "jpg" | "jpeg" | "webp" | "bmp" | "gif" | "tif" | "tiff" | "svg")
    )
}

fn is_readable_image(path: &Path) -> bool {
    path.is_file() && gtk::gdk_pixbuf::Pixbuf::from_file_at_scale(path, 4, 4, true).is_ok()
}
