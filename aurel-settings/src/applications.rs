//! Applications settings page: Default Applications (with reusable picker subpage)
//! and Removable Media & Automatic Actions (`thunar-volman`).

use crate::pages::applications_config::{self as config, AppCategory, AppEntry};
use crate::pages::locale_lists::card;
use crate::widgets::{dim_label, PageHeader};
use gtk::glib;
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::rc::Rc;

struct CategoryRow {
    category: AppCategory,
    icon: gtk::Image,
    value: gtk::Label,
}

struct ApplicationsView {
    header: PageHeader,
    stack: gtk::Stack,
    notice: gtk::Label,
    updating: Cell<bool>,
    _watch: RefCell<Option<Box<dyn std::any::Any>>>,

    // Default Applications rows
    cat_rows: Vec<CategoryRow>,

    // Reusable Application Picker subpage
    picker_search: gtk::SearchEntry,
    picker_list: gtk::ListBox,
    picker_empty: gtk::Label,
    picker_category: Cell<Option<AppCategory>>,
    picker_apps: RefCell<Vec<AppEntry>>,
    picker_current_id: RefCell<Option<String>>,

    // Removable Media & Automatic Actions
    media_section: gtk::Box,
    automount_media_switch: gtk::Switch,
    automount_drives_switch: gtk::Switch,
    autobrowse_row: gtk::ListBoxRow,
    autobrowse_switch: gtk::Switch,
    audio_cd_row: gtk::ListBoxRow,
    audio_cd_switch: gtk::Switch,
    video_dvd_row: gtk::ListBoxRow,
    video_dvd_switch: gtk::Switch,
    music_player_row: gtk::ListBoxRow,
    music_player_switch: gtk::Switch,
    camera_row: gtk::ListBoxRow,
    camera_switch: gtk::Switch,
}

pub fn build(body: &gtk::Box, header: PageHeader) {
    let stack = gtk::Stack::new();
    stack.set_transition_type(gtk::StackTransitionType::SlideLeftRight);
    stack.set_transition_duration(180);
    stack.set_vhomogeneous(false);

    let main_page = gtk::Box::new(gtk::Orientation::Vertical, 6);
    let picker_page = gtk::Box::new(gtk::Orientation::Vertical, 10);
    stack.add_named(&main_page, "main");
    stack.add_named(&picker_page, "picker");
    body.pack_start(&stack, true, true, 0);

    let notice = dim_label("");
    notice.set_no_show_all(true);
    main_page.pack_start(&notice, false, false, 0);

    // --- 1. Default Applications ---
    let defaults_section = section_box(&main_page, "Default Applications");
    let defaults_list = new_card_list();
    defaults_section.pack_start(&card(&defaults_list), false, false, 0);

    let mut cat_rows = Vec::new();
    for (idx, &cat) in AppCategory::ALL.iter().enumerate() {
        let row = gtk::ListBoxRow::new();
        row.set_activatable(true);
        row.set_widget_name(&idx.to_string());
        let hbox = row_hbox();

        let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
        let title = gtk::Label::new(Some(cat.title()));
        title.set_xalign(0.0);
        let desc = dim_label(cat.description());
        text.pack_start(&title, false, false, 0);
        text.pack_start(&desc, false, false, 0);
        hbox.pack_start(&text, true, true, 0);

        let icon = gtk::Image::from_icon_name(Some(cat.fallback_icon()), gtk::IconSize::Menu);
        hbox.pack_start(&icon, false, false, 0);

        let value = gtk::Label::new(Some("Not set"));
        value.set_xalign(1.0);
        value.set_ellipsize(gtk::pango::EllipsizeMode::End);
        value.style_context().add_class("dim-label");
        hbox.pack_start(&value, false, false, 0);

        let arrow = gtk::Image::from_icon_name(Some("go-next-symbolic"), gtk::IconSize::Menu);
        hbox.pack_end(&arrow, false, false, 0);

        row.add(&hbox);
        defaults_list.add(&row);
        cat_rows.push(CategoryRow {
            category: cat,
            icon,
            value,
        });
    }

    // --- 2. Removable Media & Automatic Actions ---
    let media_section = section_box(&main_page, "Removable Media & Automatic Actions");
    let media_list = new_card_list();
    media_section.pack_start(&card(&media_list), false, false, 0);

    let automount_media_switch = gtk::Switch::new();
    automount_media_switch.set_valign(gtk::Align::Center);
    media_list.add(&switch_row(
        "Automatic Media Handling",
        "Automatically mount removable media such as USB drives and discs",
        &automount_media_switch,
    ));

    let automount_drives_switch = gtk::Switch::new();
    automount_drives_switch.set_valign(gtk::Align::Center);
    media_list.add(&switch_row(
        "Mount Removable Drives",
        "Mount hot-plugged drives when connected",
        &automount_drives_switch,
    ));

    let autobrowse_switch = gtk::Switch::new();
    autobrowse_switch.set_valign(gtk::Align::Center);
    let autobrowse_row = switch_row(
        "Other Removable Media",
        "Browse removable media when inserted",
        &autobrowse_switch,
    );
    media_list.add(&autobrowse_row);

    let audio_cd_switch = gtk::Switch::new();
    audio_cd_switch.set_valign(gtk::Align::Center);
    let audio_cd_row = switch_row(
        "Audio CDs",
        "Play audio CDs when inserted",
        &audio_cd_switch,
    );
    media_list.add(&audio_cd_row);

    let video_dvd_switch = gtk::Switch::new();
    video_dvd_switch.set_valign(gtk::Align::Center);
    let video_dvd_row = switch_row(
        "Video DVDs",
        "Play video DVDs when inserted",
        &video_dvd_switch,
    );
    media_list.add(&video_dvd_row);

    let music_player_switch = gtk::Switch::new();
    music_player_switch.set_valign(gtk::Align::Center);
    let music_player_row = switch_row(
        "Music Players",
        "Open portable music players when connected",
        &music_player_switch,
    );
    media_list.add(&music_player_row);

    let camera_switch = gtk::Switch::new();
    camera_switch.set_valign(gtk::Align::Center);
    let camera_row = switch_row(
        "Digital Cameras",
        "Import photos when a digital camera is connected",
        &camera_switch,
    );
    media_list.add(&camera_row);

    // --- Reusable Application Picker Subpage ---
    let picker_search = gtk::SearchEntry::new();
    picker_search.set_placeholder_text(Some("Search installed applications…"));
    picker_page.pack_start(&picker_search, false, false, 0);

    let picker_list = new_card_list();
    picker_page.pack_start(&card(&picker_list), false, false, 0);

    let picker_empty = dim_label("No compatible applications are installed.");
    picker_empty.set_xalign(0.5);
    picker_empty.set_margin_top(24);
    picker_empty.set_no_show_all(true);
    picker_page.pack_start(&picker_empty, false, false, 0);

    let view = Rc::new(ApplicationsView {
        header,
        stack,
        notice,
        updating: Cell::new(false),
        _watch: RefCell::new(None),
        cat_rows,
        picker_search,
        picker_list,
        picker_empty,
        picker_category: Cell::new(None),
        picker_apps: RefCell::new(Vec::new()),
        picker_current_id: RefCell::new(None),
        media_section,
        automount_media_switch,
        automount_drives_switch,
        autobrowse_row,
        autobrowse_switch,
        audio_cd_row,
        audio_cd_switch,
        video_dvd_row,
        video_dvd_switch,
        music_player_row,
        music_player_switch,
        camera_row,
        camera_switch,
    });

    connect_signals(&view, &defaults_list);

    let v_watch = view.clone();
    *view._watch.borrow_mut() =
        config::watch_volman_changes(Rc::new(move || reload_media(&v_watch)));

    let v_map = view.clone();
    body.connect_map(move |_| {
        reload_defaults(&v_map);
        reload_media(&v_map);
    });

    reload_defaults(&view);
    reload_media(&view);
}

fn connect_signals(view: &Rc<ApplicationsView>, defaults_list: &gtk::ListBox) {
    // Open reusable application picker subpage
    {
        let v = view.clone();
        defaults_list.connect_row_activated(move |_, row| {
            let Ok(idx) = row.widget_name().parse::<usize>() else {
                return;
            };
            let Some(&cat) = AppCategory::ALL.get(idx) else {
                return;
            };
            open_picker(&v, cat);
        });
    }

    // Filter picker list
    {
        let v = view.clone();
        view.picker_search.connect_search_changed(move |_| {
            rebuild_picker_list(&v);
        });
    }

    // Apply selected application immediately
    {
        let v = view.clone();
        view.picker_list.connect_row_activated(move |_, row| {
            let id = row.widget_name().to_string();
            let Some(cat) = v.picker_category.get() else {
                return;
            };
            let app = v
                .picker_apps
                .borrow()
                .iter()
                .find(|a| a.id == id)
                .cloned();
            let Some(app) = app else {
                return;
            };
            match config::set_default(cat, &app) {
                Ok(()) => {
                    v.notice.hide();
                    *v.picker_current_id.borrow_mut() = Some(app.id.clone());
                    reload_defaults(&v);
                    rebuild_picker_list(&v);
                    v.header.back_from_subpage();
                }
                Err(err) => {
                    v.notice.set_text(&err);
                    v.notice.show();
                }
            }
        });
    }

    // Removable Media toggles
    connect_volman_switch(view, &view.automount_media_switch, "/automount-media/enabled", true);
    connect_volman_switch(view, &view.automount_drives_switch, "/automount-drives/enabled", false);
    connect_volman_switch(view, &view.autobrowse_switch, "/autobrowse/enabled", false);
    connect_volman_switch(view, &view.audio_cd_switch, "/autoplay-audio-cds/enabled", false);
    connect_volman_switch(view, &view.video_dvd_switch, "/autoplay-video-cds/enabled", false);
    connect_volman_switch(view, &view.music_player_switch, "/autoplay-ipods/enabled", false);
    connect_volman_switch(view, &view.camera_switch, "/autophoto/enabled", false);
}

fn connect_volman_switch(
    view: &Rc<ApplicationsView>,
    switch: &gtk::Switch,
    prop: &'static str,
    updates_sensitivity: bool,
) {
    let v = view.clone();
    switch.connect_state_set(move |sw, active| {
        if v.updating.get() {
            return glib::Propagation::Proceed;
        }
        if let Err(err) = config::set_volman_bool(prop, active) {
            v.notice.set_text(&err);
            v.notice.show();
            v.updating.set(true);
            sw.set_active(!active);
            v.updating.set(false);
            return glib::Propagation::Stop;
        }
        v.notice.hide();
        if updates_sensitivity {
            set_media_subrows_sensitive(&v, active);
        }
        glib::Propagation::Proceed
    });
}

fn open_picker(view: &Rc<ApplicationsView>, category: AppCategory) {
    view.picker_category.set(Some(category));
    view.picker_search.set_text("");
    let apps = config::compatible_apps(category);
    let current = config::current_default(category).map(|a| a.id);
    *view.picker_apps.borrow_mut() = apps;
    *view.picker_current_id.borrow_mut() = current;
    rebuild_picker_list(view);

    let back_stack = view.stack.clone();
    view.header.show_subpage(
        category.title(),
        Rc::new(move || back_stack.set_visible_child_name("main")),
    );
    view.stack.set_visible_child_name("picker");
    view.picker_search.grab_focus();
}

fn rebuild_picker_list(view: &ApplicationsView) {
    for child in view.picker_list.children() {
        view.picker_list.remove(&child);
    }

    let query = view.picker_search.text().trim().to_lowercase();
    let current = view.picker_current_id.borrow().clone();
    let fallback_icon = view
        .picker_category
        .get()
        .map_or("application-x-executable-symbolic", AppCategory::fallback_icon);

    let mut shown = 0;
    for app in view.picker_apps.borrow().iter() {
        if !query.is_empty()
            && !app.name.to_lowercase().contains(&query)
            && !app.description.to_lowercase().contains(&query)
        {
            continue;
        }
        shown += 1;

        let row = gtk::ListBoxRow::new();
        row.set_activatable(true);
        row.set_widget_name(&app.id);
        let hbox = row_hbox();

        let img = match app.icon {
            Some(ref gicon) => gtk::Image::from_gicon(gicon, gtk::IconSize::LargeToolbar),
            None => gtk::Image::from_icon_name(Some(fallback_icon), gtk::IconSize::LargeToolbar),
        };
        img.set_pixel_size(24);
        hbox.pack_start(&img, false, false, 0);

        let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
        let name_lbl = gtk::Label::new(Some(&app.name));
        name_lbl.set_xalign(0.0);
        text.pack_start(&name_lbl, false, false, 0);
        if !app.description.is_empty() {
            let desc_lbl = dim_label(&app.description);
            desc_lbl.set_ellipsize(gtk::pango::EllipsizeMode::End);
            text.pack_start(&desc_lbl, false, false, 0);
        }
        hbox.pack_start(&text, true, true, 0);

        if current.as_deref() == Some(app.id.as_str()) {
            let check =
                gtk::Image::from_icon_name(Some("object-select-symbolic"), gtk::IconSize::Menu);
            hbox.pack_end(&check, false, false, 0);
        }

        row.add(&hbox);
        view.picker_list.add(&row);
    }

    if shown == 0 {
        view.picker_empty.show();
    } else {
        view.picker_empty.hide();
    }
    view.picker_list.show_all();
}

fn reload_defaults(view: &ApplicationsView) {
    for cr in &view.cat_rows {
        if let Some(app) = config::current_default(cr.category) {
            cr.value.set_text(&app.name);
            if let Some(gicon) = app.icon {
                cr.icon.set_from_gicon(&gicon, gtk::IconSize::Menu);
            } else {
                cr.icon
                    .set_from_icon_name(Some(cr.category.fallback_icon()), gtk::IconSize::Menu);
            }
            cr.icon.set_pixel_size(16);
        } else {
            cr.value.set_text("Not set");
            cr.icon
                .set_from_icon_name(Some(cr.category.fallback_icon()), gtk::IconSize::Menu);
        }
    }
}

fn reload_media(view: &ApplicationsView) {
    let cfg = config::load_removable_media();
    view.media_section.set_visible(cfg.supported);
    if !cfg.supported {
        return;
    }
    view.updating.set(true);
    view.automount_media_switch.set_active(cfg.automount_media);
    view.automount_drives_switch.set_active(cfg.automount_drives);
    view.autobrowse_switch.set_active(cfg.autobrowse);
    view.audio_cd_switch.set_active(cfg.autoplay_audio_cds);
    view.video_dvd_switch.set_active(cfg.autoplay_video_dvds);
    view.music_player_switch.set_active(cfg.autoplay_ipods);
    view.camera_switch.set_active(cfg.autophoto);
    set_media_subrows_sensitive(view, cfg.automount_media);
    view.updating.set(false);
}

fn set_media_subrows_sensitive(view: &ApplicationsView, enabled: bool) {
    for row in [
        &view.autobrowse_row,
        &view.audio_cd_row,
        &view.video_dvd_row,
        &view.music_player_row,
        &view.camera_row,
    ] {
        row.set_sensitive(enabled);
    }
}

fn section_box(parent: &gtk::Box, title: &str) -> gtk::Box {
    let root = gtk::Box::new(gtk::Orientation::Vertical, 6);
    let label = gtk::Label::new(Some(title));
    label.set_xalign(0.0);
    label.set_margin_top(12);
    label.style_context().add_class("row-title");
    root.pack_start(&label, false, false, 0);
    parent.pack_start(&root, false, false, 0);
    root
}

fn new_card_list() -> gtk::ListBox {
    let list = gtk::ListBox::new();
    list.set_selection_mode(gtk::SelectionMode::None);
    list.style_context().add_class("card-list");
    list
}

fn row_hbox() -> gtk::Box {
    let hbox = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    hbox.set_margin_start(14);
    hbox.set_margin_end(14);
    hbox.set_margin_top(10);
    hbox.set_margin_bottom(10);
    hbox
}

fn switch_row(title: &str, subtitle: &str, switch: &gtk::Switch) -> gtk::ListBoxRow {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let hbox = row_hbox();
    let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
    let title_lbl = gtk::Label::new(Some(title));
    title_lbl.set_xalign(0.0);
    let sub_lbl = dim_label(subtitle);
    text.pack_start(&title_lbl, false, false, 0);
    text.pack_start(&sub_lbl, false, false, 0);
    hbox.pack_start(&text, true, true, 0);
    hbox.pack_end(switch, false, false, 0);
    row.add(&hbox);
    row
}
