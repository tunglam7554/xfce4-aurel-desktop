//! Mouse & Touchpad settings page.
//!
//! Dynamically shows Mouse and/or Touchpad sections based on detected devices,
//! reading and persisting settings through XFCE's `pointers` Xfconf channel.

use crate::pages::locale_lists::card;
use crate::pages::mouse_config::{
    self, AccelProfile, ClickMethod, DeviceKind, PointingDevice, PrimaryButton,
};
use crate::widgets::{combo_box, dim_label, ignore_scroll, PageHeader};
use gtk::glib;
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::rc::Rc;

struct MouseView {
    notice: gtk::Label,
    empty_label: gtk::Label,
    updating: Cell<bool>,
    mouse_devices: RefCell<Vec<PointingDevice>>,
    mouse_dev: RefCell<Option<PointingDevice>>,
    touchpad_dev: RefCell<Option<PointingDevice>>,
    _watch: RefCell<Option<Box<dyn std::any::Any>>>,

    // Mouse section
    mouse_section: gtk::Box,
    mouse_device_combo: gtk::ComboBoxText,
    mouse_primary_left: gtk::RadioButton,
    mouse_primary_right: gtk::RadioButton,
    mouse_speed_scale: gtk::Scale,
    mouse_natural_switch: gtk::Switch,
    mouse_accel_adaptive: gtk::RadioButton,
    mouse_accel_flat: gtk::RadioButton,

    // Touchpad section
    touchpad_section: gtk::Box,
    touchpad_info_label: gtk::Label,
    touchpad_enable_switch: gtk::Switch,
    touchpad_speed_row: gtk::ListBoxRow,
    touchpad_speed_scale: gtk::Scale,
    touchpad_natural_row: gtk::ListBoxRow,
    touchpad_natural_switch: gtk::Switch,
    touchpad_tap_row: gtk::ListBoxRow,
    touchpad_tap_switch: gtk::Switch,
    touchpad_scroll_row: gtk::ListBoxRow,
    touchpad_scroll_off: gtk::RadioButton,
    touchpad_scroll_two_finger: gtk::RadioButton,
    touchpad_scroll_edge: gtk::RadioButton,
    touchpad_click_row: gtk::ListBoxRow,
    touchpad_click_areas: gtk::RadioButton,
    touchpad_click_fingers: gtk::RadioButton,
    touchpad_dwt_row: gtk::ListBoxRow,
    touchpad_dwt_switch: gtk::Switch,
}

pub fn build(body: &gtk::Box, _header: PageHeader) {
    let notice = dim_label("");
    notice.set_no_show_all(true);
    body.pack_start(&notice, false, false, 0);

    let empty_label = dim_label("No configurable mouse or touchpad device was detected.");
    empty_label.set_no_show_all(true);
    body.pack_start(&empty_label, false, false, 0);

    // --- Mouse Section ---
    let mouse_section = section_box(body, "Mouse");
    let mouse_list = new_card_list();
    mouse_section.pack_start(&card(&mouse_list), false, false, 0);

    let mouse_device_combo = combo_box();
    mouse_device_combo.set_valign(gtk::Align::Center);
    mouse_list.add(&control_row("Device", &mouse_device_combo));

    let (primary_box, mouse_primary_left, mouse_primary_right) =
        toggle_pair("Left", "Right");
    mouse_list.add(&control_row("Primary Button", &primary_box));

    let (mouse_speed_row, mouse_speed_scale) = slider_row("Mouse Speed", -1.0, 1.0, 0.05);
    mouse_list.add(&mouse_speed_row);

    let mouse_natural_switch = gtk::Switch::new();
    mouse_natural_switch.set_valign(gtk::Align::Center);
    mouse_list.add(&switch_row(
        "Natural Scrolling",
        "Scrolling moves content in the direction of finger movement",
        &mouse_natural_switch,
    ));

    let (accel_box, mouse_accel_adaptive, mouse_accel_flat) =
        toggle_pair("Adaptive", "Flat");
    mouse_list.add(&control_row("Acceleration Profile", &accel_box));

    // --- Touchpad Section ---
    let touchpad_section = section_box(body, "Touchpad");
    let tp_list = new_card_list();
    touchpad_section.pack_start(&card(&tp_list), false, false, 0);

    let touchpad_info_label = dim_label("");
    touchpad_info_label.set_xalign(1.0);
    tp_list.add(&info_row("Device", &touchpad_info_label));

    let touchpad_enable_switch = gtk::Switch::new();
    touchpad_enable_switch.set_valign(gtk::Align::Center);
    tp_list.add(&switch_row(
        "Touchpad",
        "Enable or disable the touchpad",
        &touchpad_enable_switch,
    ));

    let (touchpad_speed_row, touchpad_speed_scale) = slider_row("Touchpad Speed", -1.0, 1.0, 0.05);
    tp_list.add(&touchpad_speed_row);

    let touchpad_natural_switch = gtk::Switch::new();
    touchpad_natural_switch.set_valign(gtk::Align::Center);
    let touchpad_natural_row = switch_row(
        "Natural Scrolling",
        "Scrolling moves content in the direction of finger movement",
        &touchpad_natural_switch,
    );
    tp_list.add(&touchpad_natural_row);

    let touchpad_tap_switch = gtk::Switch::new();
    touchpad_tap_switch.set_valign(gtk::Align::Center);
    let touchpad_tap_row = switch_row(
        "Tap to Click",
        "Tap the touchpad lightly to perform a click",
        &touchpad_tap_switch,
    );
    tp_list.add(&touchpad_tap_row);

    let scroll_group_box = gtk::Box::new(gtk::Orientation::Horizontal, 0);
    scroll_group_box.style_context().add_class("linked");
    scroll_group_box.set_valign(gtk::Align::Center);
    let touchpad_scroll_off = gtk::RadioButton::with_label("Off");
    touchpad_scroll_off.set_mode(false);
    let touchpad_scroll_two_finger =
        gtk::RadioButton::with_label_from_widget(&touchpad_scroll_off, "Two-finger");
    touchpad_scroll_two_finger.set_mode(false);
    let touchpad_scroll_edge =
        gtk::RadioButton::with_label_from_widget(&touchpad_scroll_off, "Edge");
    touchpad_scroll_edge.set_mode(false);
    scroll_group_box.pack_start(&touchpad_scroll_off, false, false, 0);
    scroll_group_box.pack_start(&touchpad_scroll_two_finger, false, false, 0);
    scroll_group_box.pack_start(&touchpad_scroll_edge, false, false, 0);
    let touchpad_scroll_row = control_row("Scrolling Method", &scroll_group_box);
    tp_list.add(&touchpad_scroll_row);

    let (click_box, touchpad_click_areas, touchpad_click_fingers) =
        toggle_pair("Button areas", "Finger");
    let touchpad_click_row = control_row("Click Method", &click_box);
    tp_list.add(&touchpad_click_row);

    let touchpad_dwt_switch = gtk::Switch::new();
    touchpad_dwt_switch.set_valign(gtk::Align::Center);
    let touchpad_dwt_row = switch_row(
        "Disable While Typing",
        "Temporarily disable the touchpad while typing",
        &touchpad_dwt_switch,
    );
    tp_list.add(&touchpad_dwt_row);

    let view = Rc::new(MouseView {
        notice,
        empty_label,
        updating: Cell::new(false),
        mouse_devices: RefCell::new(Vec::new()),
        mouse_dev: RefCell::new(None),
        touchpad_dev: RefCell::new(None),
        _watch: RefCell::new(None),
        mouse_section,
        mouse_device_combo,
        mouse_primary_left,
        mouse_primary_right,
        mouse_speed_scale,
        mouse_natural_switch,
        mouse_accel_adaptive,
        mouse_accel_flat,
        touchpad_section,
        touchpad_info_label,
        touchpad_enable_switch,
        touchpad_speed_row,
        touchpad_speed_scale,
        touchpad_natural_row,
        touchpad_natural_switch,
        touchpad_tap_row,
        touchpad_tap_switch,
        touchpad_scroll_row,
        touchpad_scroll_off,
        touchpad_scroll_two_finger,
        touchpad_scroll_edge,
        touchpad_click_row,
        touchpad_click_areas,
        touchpad_click_fingers,
        touchpad_dwt_row,
        touchpad_dwt_switch,
    });

    connect_signals(&view);
    let v_watch = view.clone();
    *view._watch.borrow_mut() = mouse_config::watch_changes(Rc::new(move || reload(&v_watch)));

    let v_map = view.clone();
    body.connect_map(move |_| reload(&v_map));
    reload(&view);
}

fn connect_signals(view: &Rc<MouseView>) {
    // Mouse device selector
    {
        let v = view.clone();
        view.mouse_device_combo.connect_changed(move |combo| {
            if v.updating.get() {
                return;
            }
            let Some(xfconf_name) = combo.active_id() else {
                return;
            };
            let selected = v
                .mouse_devices
                .borrow()
                .iter()
                .find(|d| d.xfconf_name == xfconf_name.as_str())
                .cloned();
            if let Some(dev) = selected {
                *v.mouse_dev.borrow_mut() = Some(dev.clone());
                v.updating.set(true);
                apply_mouse_settings_to_ui(&v, &dev);
                v.updating.set(false);
            }
        });
    }

    // Mouse controls
    for (btn, primary) in [
        (&view.mouse_primary_left, PrimaryButton::Left),
        (&view.mouse_primary_right, PrimaryButton::Right),
    ] {
        let v = view.clone();
        btn.connect_toggled(move |b| {
            if v.updating.get() || !b.is_active() {
                return;
            }
            if let Some(dev) = v.mouse_dev.borrow().clone() {
                show_result(&v, mouse_config::set_primary_button(&dev, primary));
            }
        });
    }
    {
        let v = view.clone();
        view.mouse_speed_scale.connect_value_changed(move |scale| {
            if v.updating.get() {
                return;
            }
            if let Some(dev) = v.mouse_dev.borrow().clone() {
                show_result(&v, mouse_config::set_pointer_speed(&dev, scale.value()));
            }
        });
    }
    {
        let v = view.clone();
        view.mouse_natural_switch.connect_state_set(move |_, active| {
            if !v.updating.get() {
                if let Some(dev) = v.mouse_dev.borrow().clone() {
                    show_result(&v, mouse_config::set_natural_scrolling(&dev, active));
                }
            }
            glib::Propagation::Proceed
        });
    }
    for (btn, profile) in [
        (&view.mouse_accel_adaptive, AccelProfile::Adaptive),
        (&view.mouse_accel_flat, AccelProfile::Flat),
    ] {
        let v = view.clone();
        btn.connect_toggled(move |b| {
            if v.updating.get() || !b.is_active() {
                return;
            }
            if let Some(dev) = v.mouse_dev.borrow().clone() {
                show_result(&v, mouse_config::set_accel_profile(&dev, profile));
            }
        });
    }

    // Touchpad controls
    {
        let v = view.clone();
        view.touchpad_enable_switch.connect_state_set(move |_, active| {
            if !v.updating.get() {
                if let Some(dev) = v.touchpad_dev.borrow().clone() {
                    show_result(&v, mouse_config::set_touchpad_enabled(&dev, active));
                    set_touchpad_rows_sensitive(&v, active);
                }
            }
            glib::Propagation::Proceed
        });
    }
    {
        let v = view.clone();
        view.touchpad_speed_scale.connect_value_changed(move |scale| {
            if v.updating.get() {
                return;
            }
            if let Some(dev) = v.touchpad_dev.borrow().clone() {
                show_result(&v, mouse_config::set_pointer_speed(&dev, scale.value()));
            }
        });
    }
    {
        let v = view.clone();
        view.touchpad_natural_switch.connect_state_set(move |_, active| {
            if !v.updating.get() {
                if let Some(dev) = v.touchpad_dev.borrow().clone() {
                    show_result(&v, mouse_config::set_natural_scrolling(&dev, active));
                }
            }
            glib::Propagation::Proceed
        });
    }
    {
        let v = view.clone();
        view.touchpad_tap_switch.connect_state_set(move |_, active| {
            if !v.updating.get() {
                if let Some(dev) = v.touchpad_dev.borrow().clone() {
                    show_result(&v, mouse_config::set_tap_to_click(&dev, active));
                }
            }
            glib::Propagation::Proceed
        });
    }
    for (btn, two_finger, edge) in [
        (&view.touchpad_scroll_off, false, false),
        (&view.touchpad_scroll_two_finger, true, false),
        (&view.touchpad_scroll_edge, false, true),
    ] {
        let v = view.clone();
        btn.connect_toggled(move |b| {
            if v.updating.get() || !b.is_active() {
                return;
            }
            if let Some(dev) = v.touchpad_dev.borrow().clone() {
                show_result(&v, mouse_config::set_scroll_method(&dev, two_finger, edge));
            }
        });
    }
    for (btn, method) in [
        (&view.touchpad_click_areas, ClickMethod::ButtonAreas),
        (&view.touchpad_click_fingers, ClickMethod::ClickFinger),
    ] {
        let v = view.clone();
        btn.connect_toggled(move |b| {
            if v.updating.get() || !b.is_active() {
                return;
            }
            if let Some(dev) = v.touchpad_dev.borrow().clone() {
                show_result(&v, mouse_config::set_click_method(&dev, method));
            }
        });
    }
    {
        let v = view.clone();
        view.touchpad_dwt_switch.connect_state_set(move |_, active| {
            if !v.updating.get() {
                if let Some(dev) = v.touchpad_dev.borrow().clone() {
                    show_result(&v, mouse_config::set_disable_while_typing(&dev, active));
                }
            }
            glib::Propagation::Proceed
        });
    }
}

fn reload(view: &Rc<MouseView>) {
    let devices = mouse_config::discover_devices();
    let mice: Vec<PointingDevice> = devices
        .iter()
        .filter(|d| d.kind == DeviceKind::Mouse)
        .cloned()
        .collect();
    let touchpad = devices
        .iter()
        .find(|d| d.kind == DeviceKind::Touchpad)
        .cloned();

    let prev_mouse_id = view.mouse_dev.borrow().as_ref().map(|d| d.xfconf_name.clone());
    let mouse = prev_mouse_id
        .as_deref()
        .and_then(|id| mice.iter().find(|d| d.xfconf_name == id).cloned())
        .or_else(|| mice.first().cloned());

    *view.mouse_devices.borrow_mut() = mice.clone();
    *view.mouse_dev.borrow_mut() = mouse.clone();
    *view.touchpad_dev.borrow_mut() = touchpad.clone();

    view.updating.set(true);

    if let Some(ref dev) = mouse {
        view.mouse_device_combo.remove_all();
        for m in &mice {
            view.mouse_device_combo
                .append(Some(&m.xfconf_name), &format!("{} · {}", m.name, m.connection));
        }
        view.mouse_device_combo
            .set_active_id(Some(&dev.xfconf_name));
        view.mouse_device_combo.set_sensitive(mice.len() > 1);
        apply_mouse_settings_to_ui(view, dev);
        view.mouse_section.show();
    } else {
        view.mouse_section.hide();
    }

    if let Some(ref dev) = touchpad {
        let s = mouse_config::load_touchpad_settings(dev);
        view.touchpad_info_label
            .set_text(&format!("{} · {}", dev.name, dev.connection));
        view.touchpad_enable_switch.set_active(s.enabled);
        view.touchpad_speed_scale.set_value(s.speed);
        view.touchpad_natural_switch.set_active(s.natural_scrolling);
        view.touchpad_tap_switch.set_active(s.tap_to_click);
        if s.two_finger_scroll {
            view.touchpad_scroll_two_finger.set_active(true);
        } else if s.edge_scroll {
            view.touchpad_scroll_edge.set_active(true);
        } else {
            view.touchpad_scroll_off.set_active(true);
        }
        match s.click_method {
            ClickMethod::ButtonAreas => view.touchpad_click_areas.set_active(true),
            ClickMethod::ClickFinger => view.touchpad_click_fingers.set_active(true),
        }
        view.touchpad_dwt_switch.set_active(s.disable_while_typing);
        set_touchpad_rows_sensitive(view, s.enabled);
        view.touchpad_section.show();
    } else {
        view.touchpad_section.hide();
    }

    if mouse.is_none() && touchpad.is_none() {
        view.empty_label.show();
    } else {
        view.empty_label.hide();
    }

    view.updating.set(false);
}

fn apply_mouse_settings_to_ui(view: &MouseView, dev: &PointingDevice) {
    let s = mouse_config::load_mouse_settings(dev);
    match s.primary_button {
        PrimaryButton::Left => view.mouse_primary_left.set_active(true),
        PrimaryButton::Right => view.mouse_primary_right.set_active(true),
    }
    view.mouse_speed_scale.set_value(s.speed);
    view.mouse_natural_switch.set_active(s.natural_scrolling);
    match s.accel_profile {
        AccelProfile::Adaptive => view.mouse_accel_adaptive.set_active(true),
        AccelProfile::Flat => view.mouse_accel_flat.set_active(true),
    }
}

fn set_touchpad_rows_sensitive(view: &MouseView, enabled: bool) {
    for row in [
        &view.touchpad_speed_row,
        &view.touchpad_natural_row,
        &view.touchpad_tap_row,
        &view.touchpad_scroll_row,
        &view.touchpad_click_row,
        &view.touchpad_dwt_row,
    ] {
        row.set_sensitive(enabled);
    }
}

fn show_result(view: &MouseView, res: Result<(), String>) {
    match res {
        Ok(()) => view.notice.hide(),
        Err(err) => {
            view.notice.set_text(&err);
            view.notice.show();
        }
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

fn info_row(title: &str, value: &gtk::Label) -> gtk::ListBoxRow {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let hbox = row_hbox();
    let label = gtk::Label::new(Some(title));
    label.set_xalign(0.0);
    hbox.pack_start(&label, false, false, 0);
    hbox.pack_end(value, true, true, 0);
    row.add(&hbox);
    row
}

fn control_row(title: &str, control: &impl IsA<gtk::Widget>) -> gtk::ListBoxRow {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let hbox = row_hbox();
    let label = gtk::Label::new(Some(title));
    label.set_xalign(0.0);
    hbox.pack_start(&label, true, true, 0);
    hbox.pack_end(control, false, false, 0);
    row.add(&hbox);
    row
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

fn toggle_pair(first_label: &str, second_label: &str) -> (gtk::Box, gtk::RadioButton, gtk::RadioButton) {
    let bx = gtk::Box::new(gtk::Orientation::Horizontal, 0);
    bx.style_context().add_class("linked");
    bx.set_valign(gtk::Align::Center);
    let first = gtk::RadioButton::with_label(first_label);
    first.set_mode(false);
    let second = gtk::RadioButton::with_label_from_widget(&first, second_label);
    second.set_mode(false);
    bx.pack_start(&first, false, false, 0);
    bx.pack_start(&second, false, false, 0);
    (bx, first, second)
}

fn slider_row(title: &str, min: f64, max: f64, step: f64) -> (gtk::ListBoxRow, gtk::Scale) {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let hbox = row_hbox();
    let title_lbl = gtk::Label::new(Some(title));
    title_lbl.set_xalign(0.0);
    title_lbl.set_width_chars(14);
    hbox.pack_start(&title_lbl, false, false, 0);

    let scale = gtk::Scale::with_range(gtk::Orientation::Horizontal, min, max, step);
    scale.set_draw_value(false);
    scale.set_hexpand(true);
    scale.add_mark(0.0, gtk::PositionType::Bottom, None);
    ignore_scroll(&scale);
    hbox.pack_start(&scale, true, true, 0);
    row.add(&hbox);
    (row, scale)
}
