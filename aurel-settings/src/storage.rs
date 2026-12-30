//! Storage settings page: Storage Overview (with device details subpage),
//! asynchronous Storage Usage breakdown, and safe Temporary Files & Trash cleanup.

use crate::pages::locale_lists::card;
use crate::pages::storage_config::{
    self as config, CleanupItem, CleanupKind, StorageVolume, UsageReport,
};
use crate::widgets::{dim_label, spawn_async, PageHeader};
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::rc::Rc;

struct StorageView {
    header: PageHeader,
    stack: gtk::Stack,
    notice: gtk::Label,
    _watch: RefCell<Vec<Box<dyn std::any::Any>>>,

    volumes: RefCell<Vec<StorageVolume>>,
    cleanup_items: RefCell<Vec<CleanupItem>>,
    scanning: Cell<bool>,

    // Overview
    primary_card: gtk::Frame,
    primary_title: gtk::Label,
    primary_subtitle: gtk::Label,
    primary_bar: gtk::LevelBar,
    primary_stats: gtk::Label,
    devices_list: gtk::ListBox,
    devices_empty: gtk::Label,

    // Usage
    usage_status: gtk::Label,
    usage_refresh_btn: gtk::Button,
    usage_list: gtk::ListBox,

    // Temporary Files & Trash
    cleanup_list: gtk::ListBox,

    // Details subpage
    details_list: gtk::ListBox,
}

pub fn build(body: &gtk::Box, header: PageHeader) {
    let stack = gtk::Stack::new();
    stack.set_transition_type(gtk::StackTransitionType::SlideLeftRight);
    stack.set_transition_duration(180);
    stack.set_vhomogeneous(false);

    let main_page = gtk::Box::new(gtk::Orientation::Vertical, 6);
    let details_page = gtk::Box::new(gtk::Orientation::Vertical, 6);
    stack.add_named(&main_page, "main");
    stack.add_named(&details_page, "details");
    body.pack_start(&stack, true, true, 0);

    let notice = dim_label("");
    notice.set_no_show_all(true);
    main_page.pack_start(&notice, false, false, 0);

    // --- 1. Storage Overview ---
    let overview_section = section_box(&main_page, "Storage Overview");

    let primary_box = gtk::Box::new(gtk::Orientation::Vertical, 8);
    primary_box.set_margin_start(14);
    primary_box.set_margin_end(14);
    primary_box.set_margin_top(12);
    primary_box.set_margin_bottom(12);

    let primary_head = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    let primary_title = gtk::Label::new(Some("System"));
    primary_title.set_xalign(0.0);
    primary_title.style_context().add_class("row-title");
    let primary_subtitle = dim_label("");
    primary_subtitle.set_xalign(1.0);
    primary_head.pack_start(&primary_title, true, true, 0);
    primary_head.pack_end(&primary_subtitle, false, false, 0);
    primary_box.pack_start(&primary_head, false, false, 0);

    let primary_bar = gtk::LevelBar::for_interval(0.0, 1.0);
    primary_bar.set_hexpand(true);
    primary_box.pack_start(&primary_bar, false, false, 0);

    let primary_stats = dim_label("");
    primary_box.pack_start(&primary_stats, false, false, 0);

    let primary_list = new_card_list();
    let primary_row = gtk::ListBoxRow::new();
    primary_row.set_activatable(false);
    primary_row.add(&primary_box);
    primary_list.add(&primary_row);
    let primary_card = card(&primary_list);
    overview_section.pack_start(&primary_card, false, false, 0);

    let devices_heading = dim_label("Storage Devices");
    devices_heading.set_margin_top(6);
    overview_section.pack_start(&devices_heading, false, false, 0);

    let devices_list = new_card_list();
    overview_section.pack_start(&card(&devices_list), false, false, 0);

    let devices_empty = dim_label("No storage devices detected.");
    devices_empty.set_no_show_all(true);
    overview_section.pack_start(&devices_empty, false, false, 0);

    // --- 2. Storage Usage ---
    let usage_header = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    usage_header.set_margin_top(12);
    let usage_title = gtk::Label::new(Some("Storage Usage"));
    usage_title.set_xalign(0.0);
    usage_title.style_context().add_class("row-title");
    let usage_status = dim_label("Analyzing…");
    let usage_refresh_btn = gtk::Button::with_label("Refresh");
    usage_refresh_btn.set_valign(gtk::Align::Center);
    usage_header.pack_start(&usage_title, true, true, 0);
    usage_header.pack_start(&usage_status, false, false, 0);
    usage_header.pack_end(&usage_refresh_btn, false, false, 0);
    main_page.pack_start(&usage_header, false, false, 0);

    let usage_list = new_card_list();
    main_page.pack_start(&card(&usage_list), false, false, 0);

    // --- 3. Temporary Files & Trash ---
    let cleanup_section = section_box(&main_page, "Temporary Files");
    let cleanup_list = new_card_list();
    cleanup_section.pack_start(&card(&cleanup_list), false, false, 0);

    // --- Details Subpage ---
    let details_section = section_box(&details_page, "Device Details");
    let details_list = new_card_list();
    details_section.pack_start(&card(&details_list), false, false, 0);

    let view = Rc::new(StorageView {
        header,
        stack,
        notice,
        _watch: RefCell::new(Vec::new()),
        volumes: RefCell::new(Vec::new()),
        cleanup_items: RefCell::new(Vec::new()),
        scanning: Cell::new(false),
        primary_card,
        primary_title,
        primary_subtitle,
        primary_bar,
        primary_stats,
        devices_list,
        devices_empty,
        usage_status,
        usage_refresh_btn,
        usage_list,
        cleanup_list,
        details_list,
    });

    connect_signals(&view);
    let v_watch = view.clone();
    *view._watch.borrow_mut() =
        config::watch_storage_changes(Rc::new(move || refresh_volumes(&v_watch)));

    let v_map = view.clone();
    body.connect_map(move |_| {
        refresh_volumes(&v_map);
        start_analysis(&v_map);
    });

    refresh_volumes(&view);
    start_analysis(&view);
}

fn connect_signals(view: &Rc<StorageView>) {
    {
        let v = view.clone();
        view.usage_refresh_btn.connect_clicked(move |_| {
            refresh_volumes(&v);
            start_analysis(&v);
        });
    }

    {
        let v = view.clone();
        view.devices_list.connect_row_activated(move |_, row| {
            let id = row.widget_name().to_string();
            let vol = v
                .volumes
                .borrow()
                .iter()
                .find(|d| d.id == id)
                .cloned();
            if let Some(vol) = vol {
                show_details(&v, &vol);
            }
        });
    }
}

fn refresh_volumes(view: &Rc<StorageView>) {
    let vols = config::discover_volumes();
    *view.volumes.borrow_mut() = vols.clone();

    if let Some(primary) = vols.iter().find(|v| v.is_primary).or_else(|| vols.first()) {
        view.primary_card.show();
        view.primary_title.set_text(&primary.display_name);
        let subtitle = if primary.fs_type.is_empty() {
            primary.drive_kind.label().to_owned()
        } else {
            format!("{} · {}", primary.drive_kind.label(), primary.fs_type)
        };
        view.primary_subtitle.set_text(&subtitle);
        view.primary_bar.set_value(primary.used_fraction());
        view.primary_stats.set_text(&format!(
            "Total: {}  ·  Used: {}  ·  Available: {}",
            config::format_bytes(primary.total_bytes),
            config::format_bytes(primary.used_bytes),
            config::format_bytes(primary.available_bytes),
        ));
    } else {
        view.primary_card.hide();
    }

    for child in view.devices_list.children() {
        view.devices_list.remove(&child);
    }

    if vols.is_empty() {
        view.devices_empty.show();
    } else {
        view.devices_empty.hide();
        for vol in &vols {
            let row = gtk::ListBoxRow::new();
            row.set_activatable(true);
            row.set_widget_name(&vol.id);

            let vbox = gtk::Box::new(gtk::Orientation::Vertical, 6);
            vbox.set_margin_start(14);
            vbox.set_margin_end(14);
            vbox.set_margin_top(10);
            vbox.set_margin_bottom(10);

            let top = gtk::Box::new(gtk::Orientation::Horizontal, 10);
            let icon = gtk::Image::from_icon_name(Some(vol.drive_kind.icon()), gtk::IconSize::Menu);
            top.pack_start(&icon, false, false, 0);

            let name_box = gtk::Box::new(gtk::Orientation::Vertical, 2);
            let name_lbl = gtk::Label::new(Some(&vol.display_name));
            name_lbl.set_xalign(0.0);
            let sub_text = match vol.mount_point {
                Some(ref mp) => format!("{} · {}", vol.drive_kind.label(), mp),
                None => format!("{} · Not mounted", vol.drive_kind.label()),
            };
            name_box.pack_start(&name_lbl, false, false, 0);
            name_box.pack_start(&dim_label(&sub_text), false, false, 0);
            top.pack_start(&name_box, true, true, 0);

            let cap_lbl = dim_label(&config::format_bytes(vol.total_bytes));
            cap_lbl.set_xalign(1.0);
            top.pack_start(&cap_lbl, false, false, 0);

            let arrow = gtk::Image::from_icon_name(Some("go-next-symbolic"), gtk::IconSize::Menu);
            top.pack_end(&arrow, false, false, 0);
            vbox.pack_start(&top, false, false, 0);

            if vol.is_mounted() {
                let bar = gtk::LevelBar::for_interval(0.0, 1.0);
                bar.set_value(vol.used_fraction());
                vbox.pack_start(&bar, false, false, 0);
            }

            row.add(&vbox);
            view.devices_list.add(&row);
        }
    }
    view.devices_list.show_all();
}

fn start_analysis(view: &Rc<StorageView>) {
    if view.scanning.replace(true) {
        return;
    }
    view.usage_refresh_btn.set_sensitive(false);
    view.usage_status.set_text("Scanning…");

    let primary_used = view
        .volumes
        .borrow()
        .iter()
        .find(|v| v.is_primary)
        .map_or(0, |v| v.used_bytes);

    let v_done = view.clone();
    spawn_async(
        move || {
            let report = config::analyze_usage(primary_used);
            let cleanup = config::scan_cleanup();
            (report, cleanup)
        },
        move |(report, cleanup)| {
            v_done.scanning.set(false);
            v_done.usage_refresh_btn.set_sensitive(true);
            v_done.usage_status.set_text(&format!(
                "Estimated ({})",
                config::format_bytes(report.total_analyzed_bytes)
            ));
            rebuild_usage_list(&v_done, &report);
            *v_done.cleanup_items.borrow_mut() = cleanup.clone();
            rebuild_cleanup_list(&v_done, &cleanup);
        },
    );
}

fn rebuild_usage_list(view: &StorageView, report: &UsageReport) {
    for child in view.usage_list.children() {
        view.usage_list.remove(&child);
    }

    for entry in &report.entries {
        let row = gtk::ListBoxRow::new();
        row.set_activatable(false);
        let vbox = gtk::Box::new(gtk::Orientation::Vertical, 4);
        vbox.set_margin_start(14);
        vbox.set_margin_end(14);
        vbox.set_margin_top(8);
        vbox.set_margin_bottom(8);

        let top = gtk::Box::new(gtk::Orientation::Horizontal, 10);
        let icon = gtk::Image::from_icon_name(Some(entry.category.icon()), gtk::IconSize::Menu);
        top.pack_start(&icon, false, false, 0);
        let title = gtk::Label::new(Some(entry.category.title()));
        title.set_xalign(0.0);
        top.pack_start(&title, true, true, 0);
        let pct = (entry.fraction * 100.0).round() as u32;
        let val = dim_label(&format!("{} ({pct}%)", config::format_bytes(entry.bytes)));
        val.set_xalign(1.0);
        top.pack_end(&val, false, false, 0);
        vbox.pack_start(&top, false, false, 0);

        let bar = gtk::LevelBar::for_interval(0.0, 1.0);
        bar.set_value(entry.fraction);
        vbox.pack_start(&bar, false, false, 0);

        row.add(&vbox);
        view.usage_list.add(&row);
    }
    view.usage_list.show_all();
}

fn rebuild_cleanup_list(view: &Rc<StorageView>, items: &[CleanupItem]) {
    for child in view.cleanup_list.children() {
        view.cleanup_list.remove(&child);
    }

    for item in items {
        let row = gtk::ListBoxRow::new();
        row.set_activatable(false);
        let hbox = row_hbox();

        let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
        let title = gtk::Label::new(Some(item.kind.title()));
        title.set_xalign(0.0);
        let sub = dim_label(item.kind.description());
        text.pack_start(&title, false, false, 0);
        text.pack_start(&sub, false, false, 0);
        hbox.pack_start(&text, true, true, 0);

        let info_text = if item.item_count > 0 {
            format!(
                "{} ({} items)",
                config::format_bytes(item.bytes),
                item.item_count
            )
        } else {
            config::format_bytes(item.bytes)
        };
        let size_lbl = dim_label(&info_text);
        size_lbl.set_xalign(1.0);
        hbox.pack_start(&size_lbl, false, false, 0);

        let btn_label = if item.kind == CleanupKind::Trash {
            "Empty Trash"
        } else {
            "Clean"
        };
        let btn = gtk::Button::with_label(btn_label);
        btn.set_valign(gtk::Align::Center);
        btn.set_sensitive(item.bytes > 0 || item.item_count > 0);
        let v = view.clone();
        let kind = item.kind;
        let bytes = item.bytes;
        btn.connect_clicked(move |_| confirm_cleanup(&v, kind, bytes));
        hbox.pack_end(&btn, false, false, 0);

        row.add(&hbox);
        view.cleanup_list.add(&row);
    }
    view.cleanup_list.show_all();
}

fn confirm_cleanup(view: &Rc<StorageView>, kind: CleanupKind, bytes: u64) {
    let parent = view
        .stack
        .toplevel()
        .and_then(|w| w.downcast::<gtk::Window>().ok());
    let title = if kind == CleanupKind::Trash {
        "Empty Trash?"
    } else {
        "Clean Selected Files?"
    };
    let dialog = gtk::MessageDialog::new(
        parent.as_ref(),
        gtk::DialogFlags::MODAL | gtk::DialogFlags::DESTROY_WITH_PARENT,
        gtk::MessageType::Warning,
        gtk::ButtonsType::None,
        title,
    );
    dialog.set_secondary_text(Some(&format!(
        "This will permanently delete {} ({}). This action cannot be undone.",
        kind.title(),
        config::format_bytes(bytes)
    )));
    dialog.add_button("Cancel", gtk::ResponseType::Cancel);
    let confirm = dialog.add_button("Delete", gtk::ResponseType::Accept);
    confirm.style_context().add_class("destructive-action");
    let resp = dialog.run();
    dialog.close();
    if resp != gtk::ResponseType::Accept {
        return;
    }

    match config::clean_category(kind) {
        Ok(()) => {
            view.notice.hide();
            refresh_volumes(view);
            start_analysis(view);
        }
        Err(err) => {
            view.notice.set_text(&err);
            view.notice.show();
        }
    }
}

fn show_details(view: &Rc<StorageView>, vol: &StorageVolume) {
    for child in view.details_list.children() {
        view.details_list.remove(&child);
    }
    let pairs = [
        ("Volume Name", vol.display_name.clone()),
        ("Device", vol.device_model.clone()),
        ("Type", vol.drive_kind.label().to_owned()),
        ("Status", vol.status_label().to_owned()),
        (
            "Mount Point",
            vol.mount_point.clone().unwrap_or_else(|| "Not mounted".to_owned()),
        ),
        (
            "Filesystem",
            if vol.fs_type.is_empty() {
                "Unknown".to_owned()
            } else {
                vol.fs_type.clone()
            },
        ),
        ("Total Capacity", config::format_bytes(vol.total_bytes)),
        (
            "Used Space",
            if vol.is_mounted() {
                config::format_bytes(vol.used_bytes)
            } else {
                "Unavailable".to_owned()
            },
        ),
        (
            "Available Space",
            if vol.is_mounted() {
                config::format_bytes(vol.available_bytes)
            } else {
                "Unavailable".to_owned()
            },
        ),
    ];
    for (k, v) in pairs {
        view.details_list.add(&crate::widgets::info_row(k, &v));
    }
    view.details_list.show_all();

    let back_stack = view.stack.clone();
    view.header.show_subpage(
        &vol.display_name,
        Rc::new(move || back_stack.set_visible_child_name("main")),
    );
    view.stack.set_visible_child_name("details");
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
