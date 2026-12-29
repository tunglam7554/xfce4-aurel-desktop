//! Sound settings page (Phase 2 Output + Phase 3 Input Audio Management).
//!
//! Main page shows summary **Output** and **Input** sections (each with Device,
//! Volume, and Configuration navigation row) plus a System Sounds placeholder.
//! Detailed controls live in `Output Configuration` and `Input Configuration`.

use crate::pages::locale_lists::card;
use crate::pages::sound_backend::{
    AudioBackend, AudioCard, AudioDevice, AudioSnapshot, Availability, BackendKind,
};
use crate::pages::sound_pulse::PulseBackend;
use crate::pages::sound_system::{self, SoundTheme, ThemePreviewer};
use crate::widgets::{combo_box, dim_label, ignore_scroll, PageHeader};
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::rc::Rc;

struct VolumeControls {
    row: gtk::ListBoxRow,
    icon: gtk::Image,
    scale: gtk::Scale,
    label: gtk::Label,
    mute_btn: gtk::ToggleButton,
}

struct SoundView {
    header: PageHeader,
    stack: gtk::Stack,
    backend: Rc<dyn AudioBackend>,
    snapshot: RefCell<AudioSnapshot>,
    updating: Cell<bool>,
    max_output_volume: Cell<u32>,
    max_input_volume: Cell<u32>,
    selected_card_index: Cell<Option<u32>>,
    selected_input_card_index: Cell<Option<u32>>,
    testing_sink: RefCell<Option<String>>,
    monitored_output_source: RefCell<Option<String>>,
    monitoring_active: Cell<bool>,
    monitored_source: RefCell<Option<String>>,
    theme_previewer: ThemePreviewer,
    _system_watch: RefCell<Vec<Box<dyn std::any::Any>>>,

    // Backend status / reconnect banner
    notice: gtk::Label,
    retry_btn: gtk::Button,

    // Main Sound page: Output summary section
    main_output_card: gtk::Frame,
    main_device_icon: gtk::Image,
    main_device_label: gtk::Label,
    main_vol: VolumeControls,
    main_config_row: gtk::ListBoxRow,

    // Main Sound page: Input summary section
    main_input_card: gtk::Frame,
    main_in_device_icon: gtk::Image,
    main_in_device_label: gtk::Label,
    main_in_vol: VolumeControls,
    main_in_config_row: gtk::ListBoxRow,

    // Subpage: Output Configuration
    output_list: gtk::ListBox,
    output_card: gtk::Frame,
    output_empty: gtk::Label,
    output_controls_card: gtk::Frame,
    sub_vol: VolumeControls,
    output_balance_row: gtk::ListBoxRow,
    output_balance_scale: gtk::Scale,
    output_balance_label: gtk::Label,
    output_balance_note: gtk::Label,
    output_profile_row: gtk::ListBoxRow,
    output_profile_combo: gtk::ComboBoxText,
    output_test_row: gtk::ListBoxRow,
    output_test_status: gtk::Label,
    output_test_btn: gtk::Button,
    output_level_row: gtk::ListBoxRow,
    output_level_bar: gtk::LevelBar,
    output_level_status: gtk::Label,
    output_error_label: gtk::Label,

    // Subpage: Input Configuration
    input_list: gtk::ListBox,
    input_card: gtk::Frame,
    input_empty: gtk::Label,
    input_controls_card: gtk::Frame,
    sub_in_vol: VolumeControls,
    input_profile_row: gtk::ListBoxRow,
    input_profile_combo: gtk::ComboBoxText,
    input_profile_empty_row: gtk::ListBoxRow,
    input_test_row: gtk::ListBoxRow,
    input_test_btn: gtk::Button,
    input_level_bar: gtk::LevelBar,
    input_level_status: gtk::Label,
    input_error_label: gtk::Label,

    // Main Sound page: System Sounds section
    event_sounds_row: gtk::ListBoxRow,
    event_sounds_switch: gtk::Switch,
    sound_theme_value: gtk::Label,
    alert_vol: VolumeControls,
    system_error_label: gtk::Label,

    // Subpage: Sound Theme
    theme_list: gtk::ListBox,
    theme_card: gtk::Frame,
    theme_empty: gtk::Label,
    theme_error_label: gtk::Label,
}

pub fn build(body: &gtk::Box, header: PageHeader) {
    let stack = gtk::Stack::new();
    stack.set_transition_type(gtk::StackTransitionType::SlideLeftRight);
    stack.set_transition_duration(180);
    stack.set_vhomogeneous(false);

    let main_page = gtk::Box::new(gtk::Orientation::Vertical, 6);
    let out_sub_page = gtk::Box::new(gtk::Orientation::Vertical, 6);
    let in_sub_page = gtk::Box::new(gtk::Orientation::Vertical, 6);
    let theme_sub_page = gtk::Box::new(gtk::Orientation::Vertical, 6);
    stack.add_named(&main_page, "main");
    stack.add_named(&out_sub_page, "output-config");
    stack.add_named(&in_sub_page, "input-config");
    stack.add_named(&theme_sub_page, "sound-theme");
    body.pack_start(&stack, true, true, 0);

    // --- Main Sound Page ---
    let notice = dim_label("Connecting to audio service…");
    notice.set_no_show_all(true);
    notice.show();
    main_page.pack_start(&notice, false, false, 0);

    let retry_btn = gtk::Button::with_label("Try Again");
    retry_btn.set_halign(gtk::Align::Start);
    retry_btn.set_no_show_all(true);
    main_page.pack_start(&retry_btn, false, false, 0);

    // 1. Output summary section
    let main_output_section = section_box(&main_page, "Output");
    let main_output_list = new_card_list();
    let main_output_card = card(&main_output_list);
    main_output_card.set_no_show_all(true);
    main_output_section.pack_start(&main_output_card, false, false, 0);

    let (main_device_row, main_device_icon, main_device_label) =
        build_device_summary_row("Output Device", "audio-speakers-symbolic", "No output device");
    main_output_list.add(&main_device_row);

    let main_vol = build_volume_row("Output Volume", "audio-volume-high-symbolic", "Mute output");
    main_output_list.add(&main_vol.row);

    let main_config_row = build_nav_row(
        "output-config",
        "Output Configuration",
        "Choose device, balance, profile, and test output",
    );
    main_output_list.add(&main_config_row);
    main_output_list.show_all();

    // 2. Input summary section (exactly 3 primary settings)
    let main_input_section = section_box(&main_page, "Input");
    let main_input_list = new_card_list();
    let main_input_card = card(&main_input_list);
    main_input_card.set_no_show_all(true);
    main_input_section.pack_start(&main_input_card, false, false, 0);

    let (main_in_device_row, main_in_device_icon, main_in_device_label) = build_device_summary_row(
        "Input Device",
        "audio-input-microphone-symbolic",
        "No input device",
    );
    main_input_list.add(&main_in_device_row);

    let main_in_vol = build_volume_row(
        "Input Volume",
        "audio-input-microphone-symbolic",
        "Mute microphone",
    );
    main_input_list.add(&main_in_vol.row);

    let main_in_config_row = build_nav_row(
        "input-config",
        "Input Configuration",
        "Choose microphone, profile, and test input",
    );
    main_input_list.add(&main_in_config_row);
    main_input_list.show_all();

    // 3. System Sounds section
    let system_section = section_box(&main_page, "System Sounds");
    let system_list = new_card_list();
    let system_card = card(&system_list);
    system_section.pack_start(&system_card, false, false, 0);

    let event_sounds_switch = gtk::Switch::new();
    event_sounds_switch.set_valign(gtk::Align::Center);
    let event_sounds_row = build_switch_row(
        "System Sound Effects",
        "Play sounds for desktop alerts and interface events",
        &event_sounds_switch,
    );
    system_list.add(&event_sounds_row);

    let (sound_theme_row, sound_theme_value) = build_nav_value_row(
        "sound-theme",
        "Sound Theme",
        "Default",
    );
    system_list.add(&sound_theme_row);

    let alert_vol = build_volume_row(
        "Alert Volume",
        "audio-volume-medium-symbolic",
        "Mute alert sounds",
    );
    system_list.add(&alert_vol.row);
    system_list.show_all();
    alert_vol.row.set_no_show_all(true);
    alert_vol.row.hide();

    let system_error_label = dim_label("");
    system_error_label.set_no_show_all(true);
    system_section.pack_start(&system_error_label, false, false, 0);

    // --- Subpage: Output Configuration ---
    let sub_device_section = section_box(&out_sub_page, "Output Device");
    let output_list = new_card_list();
    let output_card = card(&output_list);
    output_card.show_all();
    output_card.set_no_show_all(true);
    sub_device_section.pack_start(&output_card, false, false, 0);

    let output_empty = dim_label("No output devices available.");
    output_empty.set_no_show_all(true);
    sub_device_section.pack_start(&output_empty, false, false, 0);

    let sub_controls_section = section_box(&out_sub_page, "Configuration & Controls");
    let output_controls_list = new_card_list();
    let output_controls_card = card(&output_controls_list);
    output_controls_card.set_no_show_all(true);
    sub_controls_section.pack_start(&output_controls_card, false, false, 0);

    let sub_vol = build_volume_row("Output Volume", "audio-volume-high-symbolic", "Mute output");
    output_controls_list.add(&sub_vol.row);

    let (output_balance_row, output_balance_scale, output_balance_label, output_balance_note) =
        build_balance_row();
    output_controls_list.add(&output_balance_row);

    let (output_level_row, output_level_bar, output_level_status) = build_output_level_row();
    output_controls_list.add(&output_level_row);

    let output_profile_combo = combo_box();
    output_profile_combo.set_valign(gtk::Align::Center);
    let output_profile_row = build_control_row("Configuration", &output_profile_combo);
    output_controls_list.add(&output_profile_row);

    let (output_test_row, output_test_status, output_test_btn) = build_test_row();
    output_controls_list.add(&output_test_row);
    output_controls_list.show_all();

    let output_error_label = dim_label("");
    output_error_label.set_no_show_all(true);
    out_sub_page.pack_start(&output_error_label, false, false, 0);

    // --- Subpage: Input Configuration ---
    let sub_in_device_section = section_box(&in_sub_page, "Input Device");
    let input_list = new_card_list();
    let input_card = card(&input_list);
    input_card.show_all();
    input_card.set_no_show_all(true);
    sub_in_device_section.pack_start(&input_card, false, false, 0);

    let input_empty = dim_label("No input devices available.");
    input_empty.set_no_show_all(true);
    sub_in_device_section.pack_start(&input_empty, false, false, 0);

    let sub_in_controls_section = section_box(&in_sub_page, "Configuration & Controls");
    let input_controls_list = new_card_list();
    let input_controls_card = card(&input_controls_list);
    input_controls_card.set_no_show_all(true);
    sub_in_controls_section.pack_start(&input_controls_card, false, false, 0);

    let sub_in_vol = build_volume_row(
        "Input Volume",
        "audio-input-microphone-symbolic",
        "Mute microphone",
    );
    input_controls_list.add(&sub_in_vol.row);

    let input_profile_combo = combo_box();
    input_profile_combo.set_valign(gtk::Align::Center);
    let input_profile_row = build_control_row("Configuration", &input_profile_combo);
    input_controls_list.add(&input_profile_row);

    let input_profile_empty_row = build_note_row(
        "Configuration",
        "This device does not provide additional input configurations.",
    );
    input_controls_list.add(&input_profile_empty_row);

    let (input_test_row, input_test_btn, input_level_bar, input_level_status) =
        build_mic_test_row();
    input_controls_list.add(&input_test_row);
    input_controls_list.show_all();

    let input_error_label = dim_label("");
    input_error_label.set_no_show_all(true);
    in_sub_page.pack_start(&input_error_label, false, false, 0);

    // --- Subpage: Sound Theme ---
    let theme_section = section_box(&theme_sub_page, "Available Sound Themes");
    let theme_list = new_card_list();
    let theme_card = card(&theme_list);
    theme_card.show_all();
    theme_card.set_no_show_all(true);
    theme_section.pack_start(&theme_card, false, false, 0);

    let theme_empty = dim_label("No configurable sound themes were found on this system.");
    theme_empty.set_no_show_all(true);
    theme_section.pack_start(&theme_empty, false, false, 0);

    let theme_error_label = dim_label("");
    theme_error_label.set_no_show_all(true);
    theme_sub_page.pack_start(&theme_error_label, false, false, 0);

    let backend: Rc<dyn AudioBackend> = Rc::new(PulseBackend::new());
    let view = Rc::new(SoundView {
        header,
        stack,
        backend,
        snapshot: RefCell::new(AudioSnapshot::default()),
        updating: Cell::new(false),
        max_output_volume: Cell::new(100),
        max_input_volume: Cell::new(100),
        selected_card_index: Cell::new(None),
        selected_input_card_index: Cell::new(None),
        testing_sink: RefCell::new(None),
        monitored_output_source: RefCell::new(None),
        monitoring_active: Cell::new(false),
        monitored_source: RefCell::new(None),
        theme_previewer: ThemePreviewer::new(),
        _system_watch: RefCell::new(Vec::new()),
        notice,
        retry_btn,
        main_output_card,
        main_device_icon,
        main_device_label,
        main_vol,
        main_config_row,
        main_input_card,
        main_in_device_icon,
        main_in_device_label,
        main_in_vol,
        main_in_config_row,
        output_list,
        output_card,
        output_empty,
        output_controls_card,
        sub_vol,
        output_balance_row,
        output_balance_scale,
        output_balance_label,
        output_balance_note,
        output_profile_row,
        output_profile_combo,
        output_test_row,
        output_test_status,
        output_test_btn,
        output_level_row,
        output_level_bar,
        output_level_status,
        output_error_label,
        input_list,
        input_card,
        input_empty,
        input_controls_card,
        sub_in_vol,
        input_profile_row,
        input_profile_combo,
        input_profile_empty_row,
        input_test_row,
        input_test_btn,
        input_level_bar,
        input_level_status,
        input_error_label,
        event_sounds_row,
        event_sounds_switch,
        sound_theme_value,
        alert_vol,
        system_error_label,
        theme_list,
        theme_card,
        theme_empty,
        theme_error_label,
    });

    view.main_output_card.hide();
    view.main_input_card.hide();
    main_page.show_all();
    out_sub_page.show_all();
    in_sub_page.show_all();
    theme_sub_page.show_all();
    view.stack.show();

    reload_system_sounds(&view);
    connect_signals(&view, &main_output_list, &main_input_list, &system_list);

    let view_watch = view.clone();
    *view._system_watch.borrow_mut() = sound_system::watch_external_changes(Rc::new(move || {
        reload_system_sounds(&view_watch);
    }));

    let view_for_backend = view.clone();
    view.backend.connect(Rc::new(move |snap| {
        apply_snapshot(&view_for_backend, snap);
    }));

    let view_for_err = view.clone();
    view.backend.set_error_handler(Rc::new(move |msg| {
        let current = view_for_err.stack.visible_child_name();
        if current.as_deref() == Some("input-config") {
            view_for_err.input_error_label.set_text(&msg);
            view_for_err.input_error_label.show();
        } else {
            view_for_err.output_error_label.set_text(&msg);
            view_for_err.output_error_label.show();
        }
    }));

    let view_unmap = view.clone();
    body.connect_unmap(move |_| {
        stop_test(&view_unmap);
        stop_output_monitor(&view_unmap);
        stop_mic_monitor(&view_unmap);
        view_unmap.theme_previewer.stop();
    });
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

fn build_device_summary_row(
    title_text: &str,
    icon_name: &str,
    default_label: &str,
) -> (gtk::ListBoxRow, gtk::Image, gtk::Label) {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let hbox = row_hbox();

    let icon = gtk::Image::from_icon_name(Some(icon_name), gtk::IconSize::Menu);
    hbox.pack_start(&icon, false, false, 0);

    let title = gtk::Label::new(Some(title_text));
    title.set_xalign(0.0);
    hbox.pack_start(&title, false, false, 0);

    let name_lbl = gtk::Label::new(Some(default_label));
    name_lbl.set_xalign(1.0);
    name_lbl.set_ellipsize(gtk::pango::EllipsizeMode::End);
    name_lbl.style_context().add_class("dim-label");
    hbox.pack_end(&name_lbl, true, true, 0);

    row.add(&hbox);
    (row, icon, name_lbl)
}

fn build_nav_row(widget_name: &str, title: &str, subtitle: &str) -> gtk::ListBoxRow {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(true);
    row.set_widget_name(widget_name);
    let hbox = row_hbox();

    let icon = gtk::Image::from_icon_name(Some("preferences-system-symbolic"), gtk::IconSize::Menu);
    hbox.pack_start(&icon, false, false, 0);

    let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
    let title_lbl = gtk::Label::new(Some(title));
    title_lbl.set_xalign(0.0);
    let sub_lbl = dim_label(subtitle);
    text.pack_start(&title_lbl, false, false, 0);
    text.pack_start(&sub_lbl, false, false, 0);
    hbox.pack_start(&text, true, true, 0);

    let arrow = gtk::Image::from_icon_name(Some("go-next-symbolic"), gtk::IconSize::Menu);
    hbox.pack_end(&arrow, false, false, 0);

    row.add(&hbox);
    row
}

fn build_switch_row(title: &str, subtitle: &str, switch: &gtk::Switch) -> gtk::ListBoxRow {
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

fn build_nav_value_row(widget_name: &str, title: &str, value: &str) -> (gtk::ListBoxRow, gtk::Label) {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(true);
    row.set_widget_name(widget_name);
    let hbox = row_hbox();

    let title_lbl = gtk::Label::new(Some(title));
    title_lbl.set_xalign(0.0);
    hbox.pack_start(&title_lbl, false, false, 0);

    let val_lbl = gtk::Label::new(Some(value));
    val_lbl.set_xalign(1.0);
    val_lbl.set_ellipsize(gtk::pango::EllipsizeMode::End);
    val_lbl.style_context().add_class("dim-label");
    hbox.pack_start(&val_lbl, true, true, 0);

    let arrow = gtk::Image::from_icon_name(Some("go-next-symbolic"), gtk::IconSize::Menu);
    hbox.pack_end(&arrow, false, false, 0);

    row.add(&hbox);
    (row, val_lbl)
}

fn build_control_row(title: &str, control: &impl IsA<gtk::Widget>) -> gtk::ListBoxRow {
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

fn build_note_row(title: &str, note: &str) -> gtk::ListBoxRow {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let hbox = row_hbox();
    let label = gtk::Label::new(Some(title));
    label.set_xalign(0.0);
    let note_lbl = dim_label(note);
    note_lbl.set_xalign(1.0);
    hbox.pack_start(&label, false, false, 0);
    hbox.pack_end(&note_lbl, true, true, 0);
    row.add(&hbox);
    row
}

fn build_volume_row(title: &str, icon_name: &str, mute_tooltip: &str) -> VolumeControls {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let hbox = row_hbox();

    let icon = gtk::Image::from_icon_name(Some(icon_name), gtk::IconSize::Menu);
    hbox.pack_start(&icon, false, false, 0);

    let title_lbl = gtk::Label::new(Some(title));
    title_lbl.set_xalign(0.0);
    title_lbl.set_width_chars(14);
    hbox.pack_start(&title_lbl, false, false, 0);

    let scale = gtk::Scale::with_range(gtk::Orientation::Horizontal, 0.0, 100.0, 1.0);
    scale.set_draw_value(false);
    scale.set_hexpand(true);
    ignore_scroll(&scale);
    hbox.pack_start(&scale, true, true, 0);

    let label = gtk::Label::new(Some("100%"));
    label.set_width_chars(5);
    label.set_xalign(1.0);
    label.style_context().add_class("dim-label");
    hbox.pack_start(&label, false, false, 0);

    let mute_btn = gtk::ToggleButton::new();
    mute_btn.set_tooltip_text(Some(mute_tooltip));
    mute_btn.set_valign(gtk::Align::Center);
    mute_btn.add(&gtk::Image::from_icon_name(
        Some("audio-volume-muted-symbolic"),
        gtk::IconSize::Menu,
    ));
    hbox.pack_end(&mute_btn, false, false, 0);

    row.add(&hbox);
    VolumeControls {
        row,
        icon,
        scale,
        label,
        mute_btn,
    }
}

fn build_balance_row() -> (gtk::ListBoxRow, gtk::Scale, gtk::Label, gtk::Label) {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let vbox = gtk::Box::new(gtk::Orientation::Vertical, 6);
    vbox.set_margin_start(14);
    vbox.set_margin_end(14);
    vbox.set_margin_top(10);
    vbox.set_margin_bottom(10);

    let top = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    let title = gtk::Label::new(Some("Balance"));
    title.set_xalign(0.0);
    top.pack_start(&title, true, true, 0);
    let value_lbl = gtk::Label::new(Some("Center"));
    value_lbl.set_xalign(1.0);
    value_lbl.style_context().add_class("dim-label");
    top.pack_end(&value_lbl, false, false, 0);
    vbox.pack_start(&top, false, false, 0);

    let slider_box = gtk::Box::new(gtk::Orientation::Horizontal, 10);
    let left_lbl = dim_label("Left");
    let scale = gtk::Scale::with_range(gtk::Orientation::Horizontal, -1.0, 1.0, 0.05);
    scale.set_draw_value(false);
    scale.set_hexpand(true);
    scale.add_mark(0.0, gtk::PositionType::Bottom, None);
    ignore_scroll(&scale);
    let right_lbl = dim_label("Right");
    slider_box.pack_start(&left_lbl, false, false, 0);
    slider_box.pack_start(&scale, true, true, 0);
    slider_box.pack_start(&right_lbl, false, false, 0);
    vbox.pack_start(&slider_box, false, false, 0);

    let note = dim_label("Balance adjustment is not supported by this device.");
    note.set_no_show_all(true);
    vbox.pack_start(&note, false, false, 0);

    row.add(&vbox);
    (row, scale, value_lbl, note)
}

fn build_test_row() -> (gtk::ListBoxRow, gtk::Label, gtk::Button) {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let hbox = row_hbox();

    let text_box = gtk::Box::new(gtk::Orientation::Vertical, 2);
    let title = gtk::Label::new(Some("Test Output"));
    title.set_xalign(0.0);
    let status = dim_label("Play a short test tone on the selected device");
    text_box.pack_start(&title, false, false, 0);
    text_box.pack_start(&status, false, false, 0);
    hbox.pack_start(&text_box, true, true, 0);

    let btn = gtk::Button::with_label("Test");
    btn.set_valign(gtk::Align::Center);
    hbox.pack_end(&btn, false, false, 0);

    row.add(&hbox);
    (row, status, btn)
}

fn build_output_level_row() -> (gtk::ListBoxRow, gtk::LevelBar, gtk::Label) {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let vbox = gtk::Box::new(gtk::Orientation::Vertical, 6);
    vbox.set_margin_start(14);
    vbox.set_margin_end(14);
    vbox.set_margin_top(10);
    vbox.set_margin_bottom(10);

    let top = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    let title = gtk::Label::new(Some("Output Level"));
    title.set_xalign(0.0);
    top.pack_start(&title, true, true, 0);
    let status = dim_label("No signal");
    status.set_xalign(1.0);
    top.pack_end(&status, false, false, 0);
    vbox.pack_start(&top, false, false, 0);

    let level_bar = gtk::LevelBar::for_interval(0.0, 1.0);
    level_bar.set_hexpand(true);
    vbox.pack_start(&level_bar, false, false, 0);

    row.add(&vbox);
    (row, level_bar, status)
}

fn build_mic_test_row() -> (gtk::ListBoxRow, gtk::Button, gtk::LevelBar, gtk::Label) {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let vbox = gtk::Box::new(gtk::Orientation::Vertical, 8);
    vbox.set_margin_start(14);
    vbox.set_margin_end(14);
    vbox.set_margin_top(10);
    vbox.set_margin_bottom(10);

    let top = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    let text_box = gtk::Box::new(gtk::Orientation::Vertical, 2);
    let title = gtk::Label::new(Some("Input Level"));
    title.set_xalign(0.0);
    let desc = dim_label("Monitor microphone activity in real time (audio is not recorded)");
    text_box.pack_start(&title, false, false, 0);
    text_box.pack_start(&desc, false, false, 0);
    top.pack_start(&text_box, true, true, 0);

    let btn = gtk::Button::with_label("Test Microphone");
    btn.set_valign(gtk::Align::Center);
    top.pack_end(&btn, false, false, 0);
    vbox.pack_start(&top, false, false, 0);

    let meter_box = gtk::Box::new(gtk::Orientation::Horizontal, 10);
    let level_bar = gtk::LevelBar::for_interval(0.0, 1.0);
    level_bar.set_hexpand(true);
    level_bar.set_valign(gtk::Align::Center);
    let status = dim_label("Off");
    status.set_width_chars(12);
    status.set_xalign(1.0);
    meter_box.pack_start(&level_bar, true, true, 0);
    meter_box.pack_end(&status, false, false, 0);
    vbox.pack_start(&meter_box, false, false, 0);

    row.add(&vbox);
    (row, btn, level_bar, status)
}

fn connect_signals(
    view: &Rc<SoundView>,
    main_output_list: &gtk::ListBox,
    main_input_list: &gtk::ListBox,
    system_list: &gtk::ListBox,
) {
    {
        let v = view.clone();
        view.retry_btn.connect_clicked(move |_| {
            v.notice.set_text("Reconnecting to audio service…");
            v.notice.show();
            v.retry_btn.hide();
            v.backend.reconnect();
        });
    }

    // Open Output Configuration subpage
    {
        let v = view.clone();
        main_output_list.connect_row_activated(move |_, row| {
            if row.widget_name() == "output-config" {
                let back_stack = v.stack.clone();
                let v_back = v.clone();
                v.header.show_subpage(
                    "Output Configuration",
                    Rc::new(move || {
                        stop_output_monitor(&v_back);
                        back_stack.set_visible_child_name("main");
                    }),
                );
                v.stack.set_visible_child_name("output-config");
                ensure_output_monitor(&v);
            }
        });
    }

    // Open Input Configuration subpage
    {
        let v = view.clone();
        main_input_list.connect_row_activated(move |_, row| {
            if row.widget_name() == "input-config" {
                let back_stack = v.stack.clone();
                let v_back = v.clone();
                v.header.show_subpage(
                    "Input Configuration",
                    Rc::new(move || {
                        stop_mic_monitor(&v_back);
                        back_stack.set_visible_child_name("main");
                    }),
                );
                v.stack.set_visible_child_name("input-config");
            }
        });
    }

    // Output device selection
    {
        let v = view.clone();
        view.output_list.connect_row_activated(move |_, row| {
            let id = row.widget_name().to_string();
            if !id.is_empty() {
                v.output_error_label.hide();
                stop_test(&v);
                v.backend.set_default_output(&id);
            }
        });
    }

    // Input device selection
    {
        let v = view.clone();
        view.input_list.connect_row_activated(move |_, row| {
            let id = row.widget_name().to_string();
            if !id.is_empty() {
                v.input_error_label.hide();
                stop_mic_monitor(&v);
                v.backend.set_default_input(&id);
            }
        });
    }

    connect_volume_pair(view, &view.main_vol, &view.sub_vol, false);
    connect_volume_pair(view, &view.sub_vol, &view.main_vol, false);
    connect_volume_pair(view, &view.main_in_vol, &view.sub_in_vol, true);
    connect_volume_pair(view, &view.sub_in_vol, &view.main_in_vol, true);

    // Output balance slider
    {
        let v = view.clone();
        view.output_balance_scale.connect_value_changed(move |scale| {
            if v.updating.get() {
                return;
            }
            let mut bal = scale.value() as f32;
            if bal.abs() < 0.04 {
                bal = 0.0;
            }
            v.output_balance_label.set_text(&format_balance(bal));
            if let Some(name) = selected_output_name(&v) {
                v.backend.set_output_balance(&name, bal);
            }
        });
    }

    // Output card profile
    {
        let v = view.clone();
        view.output_profile_combo.connect_changed(move |combo| {
            if v.updating.get() {
                return;
            }
            let Some(profile_id) = combo.active_id() else {
                return;
            };
            v.output_error_label.hide();
            if let Some(idx) = v.selected_card_index.get() {
                v.backend.set_card_profile(idx, &profile_id);
            }
        });
    }

    // Input card profile
    {
        let v = view.clone();
        view.input_profile_combo.connect_changed(move |combo| {
            if v.updating.get() {
                return;
            }
            let Some(profile_id) = combo.active_id() else {
                return;
            };
            v.input_error_label.hide();
            stop_mic_monitor(&v);
            if let Some(idx) = v.selected_input_card_index.get() {
                v.backend.set_card_profile(idx, &profile_id);
            }
        });
    }

    // Output test button
    {
        let v = view.clone();
        view.output_test_btn.connect_clicked(move |_| {
            if v.backend.is_output_test_playing() {
                stop_test(&v);
                return;
            }
            let Some(dev) = selected_output(&v) else {
                v.output_test_status.set_text("No output device selected.");
                return;
            };
            if dev.availability == Availability::Unavailable {
                v.output_test_status
                    .set_text("Selected output device is unplugged or unavailable.");
                return;
            }
            *v.testing_sink.borrow_mut() = Some(dev.name.clone());
            v.output_test_btn.set_label("Stop");
            v.output_test_status.set_text("Playing test tone…");

            let v_done = v.clone();
            v.backend.start_output_test(
                &dev.name,
                Rc::new(move |err| {
                    *v_done.testing_sink.borrow_mut() = None;
                    v_done.output_test_btn.set_label("Test");
                    if let Some(msg) = err {
                        v_done.output_test_status.set_text(&msg);
                    } else {
                        v_done
                            .output_test_status
                            .set_text("Play a short test tone on the selected device");
                    }
                }),
            );
        });
    }

    // Open Sound Theme subpage
    {
        let v = view.clone();
        system_list.connect_row_activated(move |_, row| {
            if row.widget_name() == "sound-theme" {
                reload_system_sounds(&v);
                let back_stack = v.stack.clone();
                let v_back = v.clone();
                v.header.show_subpage(
                    "Sound Theme",
                    Rc::new(move || {
                        v_back.theme_previewer.stop();
                        back_stack.set_visible_child_name("main");
                    }),
                );
                v.stack.set_visible_child_name("sound-theme");
            }
        });
    }

    // System Sound Effects toggle
    {
        let v = view.clone();
        view.event_sounds_switch.connect_state_set(move |sw, active| {
            if v.updating.get() {
                return gtk::glib::Propagation::Proceed;
            }
            v.system_error_label.hide();
            if let Err(err) = sound_system::set_event_sounds_enabled(active) {
                v.system_error_label.set_text(&err);
                v.system_error_label.show();
                v.updating.set(true);
                sw.set_active(!active);
                v.updating.set(false);
                return gtk::glib::Propagation::Stop;
            }
            gtk::glib::Propagation::Proceed
        });
    }

    // Sound Theme selection
    {
        let v = view.clone();
        view.theme_list.connect_row_activated(move |_, row| {
            let id = row.widget_name().to_string();
            if id.is_empty() {
                return;
            }
            v.theme_error_label.hide();
            v.theme_previewer.stop();
            match sound_system::set_sound_theme(&id) {
                Ok(()) => reload_system_sounds(&v),
                Err(err) => {
                    v.theme_error_label.set_text(&err);
                    v.theme_error_label.show();
                    reload_system_sounds(&v);
                }
            }
        });
    }

    // Alert volume slider & mute
    {
        let v = view.clone();
        view.alert_vol.scale.connect_value_changed(move |scale| {
            if v.updating.get() {
                return;
            }
            let pct = scale.value().round().clamp(0.0, 100.0) as u32;
            let muted = v.alert_vol.mute_btn.is_active();
            v.alert_vol.label.set_text(&format!("{pct}%"));
            set_volume_icon(&v.alert_vol.icon, pct, muted, false);
            v.backend.set_alert_volume(pct, muted);
        });
    }
    {
        let v = view.clone();
        view.alert_vol.mute_btn.connect_toggled(move |btn| {
            if v.updating.get() {
                return;
            }
            let muted = btn.is_active();
            let pct = v.alert_vol.scale.value().round().clamp(0.0, 100.0) as u32;
            set_volume_icon(&v.alert_vol.icon, pct, muted, false);
            v.backend.set_alert_volume(pct, muted);
        });
    }

    // Microphone test button
    {
        let v = view.clone();
        view.input_test_btn.connect_clicked(move |_| {
            if v.monitoring_active.get() {
                stop_mic_monitor(&v);
            } else {
                start_mic_monitor(&v);
            }
        });
    }
}

fn connect_volume_pair(
    view: &Rc<SoundView>,
    primary: &VolumeControls,
    mirror: &VolumeControls,
    is_input: bool,
) {
    let v = view.clone();
    let p_icon = primary.icon.clone();
    let p_label = primary.label.clone();
    let p_mute = primary.mute_btn.clone();
    let m_icon = mirror.icon.clone();
    let m_scale = mirror.scale.clone();
    let m_label = mirror.label.clone();
    primary.scale.connect_value_changed(move |scale| {
        if v.updating.get() {
            return;
        }
        let max = if is_input {
            f64::from(v.max_input_volume.get())
        } else {
            f64::from(v.max_output_volume.get())
        };
        let pct = scale.value().round().clamp(0.0, max) as u32;
        let muted = p_mute.is_active();
        v.updating.set(true);
        m_scale.set_value(f64::from(pct));
        v.updating.set(false);
        p_label.set_text(&format!("{pct}%"));
        m_label.set_text(&format!("{pct}%"));
        set_volume_icon(&p_icon, pct, muted, is_input);
        set_volume_icon(&m_icon, pct, muted, is_input);
        if is_input {
            if let Some(name) = selected_input_name(&v) {
                v.backend.set_input_volume(&name, pct);
            }
        } else if let Some(name) = selected_output_name(&v) {
            v.backend.set_output_volume(&name, pct);
        }
    });

    let v = view.clone();
    let p_icon = primary.icon.clone();
    let p_scale = primary.scale.clone();
    let m_icon = mirror.icon.clone();
    let m_mute = mirror.mute_btn.clone();
    primary.mute_btn.connect_toggled(move |btn| {
        if v.updating.get() {
            return;
        }
        let muted = btn.is_active();
        let pct = p_scale.value().round() as u32;
        v.updating.set(true);
        m_mute.set_active(muted);
        v.updating.set(false);
        set_volume_icon(&p_icon, pct, muted, is_input);
        set_volume_icon(&m_icon, pct, muted, is_input);
        if is_input {
            if let Some(name) = selected_input_name(&v) {
                v.backend.set_input_mute(&name, muted);
            }
            if v.monitoring_active.get() && muted {
                v.input_level_status.set_text("Muted");
            }
        } else if let Some(name) = selected_output_name(&v) {
            v.backend.set_output_mute(&name, muted);
        }
    });
}

fn apply_snapshot(view: &Rc<SoundView>, snap: AudioSnapshot) {
    *view.snapshot.borrow_mut() = snap.clone();

    if snap.backend == BackendKind::Unavailable {
        let msg = snap.error.unwrap_or_else(|| {
            "Audio service is unavailable. Make sure PipeWire or PulseAudio is running.".to_owned()
        });
        view.notice.set_text(&msg);
        view.notice.show();
        view.retry_btn.show();
        view.main_output_card.hide();
        view.main_input_card.hide();
        stop_test(view);
        stop_output_monitor(view);
        stop_mic_monitor(view);
        return;
    }

    view.notice.hide();
    view.retry_btn.hide();
    view.main_output_card.show();
    view.main_input_card.show();

    view.updating.set(true);

    // --- Output ---
    let visible_outputs: Vec<AudioDevice> = snap
        .outputs
        .iter()
        .filter(|d| d.availability != Availability::Unavailable)
        .cloned()
        .collect();

    rebuild_device_list(&view.output_list, &visible_outputs, false);

    if visible_outputs.is_empty() {
        view.main_device_icon
            .set_from_icon_name(Some("audio-speakers-symbolic"), gtk::IconSize::Menu);
        view.main_device_label.set_text("No output device");
        view.main_vol.row.hide();

        view.output_card.hide();
        view.output_empty.show();
        view.sub_vol.row.hide();
        view.output_balance_row.hide();
        view.output_test_row.hide();
        view.output_level_row.hide();
        stop_test(view);
        stop_output_monitor(view);

        let fallback_card = fallback_card_index(&view.selected_card_index, &snap.cards);
        let has_profiles = populate_profiles(
            &view.output_profile_combo,
            &view.output_profile_row,
            None,
            fallback_card,
            &snap.cards,
        );
        view.output_controls_card.set_visible(has_profiles);
        view.main_config_row.show();
    } else {
        view.output_card.show();
        view.output_empty.hide();
        view.output_controls_card.show();
        view.main_config_row.show();

        let active_out = visible_outputs
            .iter()
            .find(|d| d.is_default)
            .or_else(|| visible_outputs.first());

        if let Some(dev) = active_out {
            if let Some(card_idx) = dev.card_index {
                view.selected_card_index.set(Some(card_idx));
            }
            view.main_device_icon
                .set_from_icon_name(Some(device_icon_name(dev, false)), gtk::IconSize::Menu);
            view.main_device_label.set_text(&dev.description);

            if let Some(ref testing) = *view.testing_sink.borrow() {
                if testing != &dev.name || dev.availability == Availability::Unavailable {
                    drop(view.testing_sink.borrow_mut());
                    stop_test(view);
                }
            }

            sync_volume_pair(
                &view.max_output_volume,
                &view.main_vol,
                &view.sub_vol,
                dev,
                false,
            );

            view.output_balance_row.show();
            if dev.supports_balance {
                view.output_balance_scale.set_sensitive(true);
                view.output_balance_scale.set_value(f64::from(dev.balance));
                view.output_balance_label
                    .set_text(&format_balance(dev.balance));
                view.output_balance_note.hide();
            } else {
                view.output_balance_scale.set_sensitive(false);
                view.output_balance_scale.set_value(0.0);
                view.output_balance_label.set_text("Unavailable");
                view.output_balance_note.show();
            }

            populate_profiles(
                &view.output_profile_combo,
                &view.output_profile_row,
                None,
                dev.card_index.or(view.selected_card_index.get()),
                &snap.cards,
            );
            view.output_test_row.show();
            if dev.monitor_source_name.is_some() {
                view.output_level_row.show();
                if view.stack.visible_child_name().as_deref() == Some("output-config") {
                    ensure_output_monitor(view);
                }
            } else {
                view.output_level_row.hide();
                stop_output_monitor(view);
            }
        }
    }

    // --- Input ---
    let visible_inputs: Vec<AudioDevice> = snap
        .inputs
        .iter()
        .filter(|d| d.availability != Availability::Unavailable)
        .cloned()
        .collect();

    rebuild_device_list(&view.input_list, &visible_inputs, true);

    if visible_inputs.is_empty() {
        view.main_in_device_icon
            .set_from_icon_name(Some("audio-input-microphone-symbolic"), gtk::IconSize::Menu);
        view.main_in_device_label.set_text("No input device");
        view.main_in_vol.row.hide();

        view.input_card.hide();
        view.input_empty.show();
        view.sub_in_vol.row.hide();
        view.input_test_row.hide();
        stop_mic_monitor(view);

        let fallback_card = fallback_card_index(&view.selected_input_card_index, &snap.cards);
        let has_profiles = populate_profiles(
            &view.input_profile_combo,
            &view.input_profile_row,
            Some(&view.input_profile_empty_row),
            fallback_card,
            &snap.cards,
        );
        view.input_controls_card.set_visible(has_profiles);
        view.main_in_config_row.show();
    } else {
        view.input_card.show();
        view.input_empty.hide();
        view.input_controls_card.show();
        view.main_in_config_row.show();

        let active_in = visible_inputs
            .iter()
            .find(|d| d.is_default)
            .or_else(|| visible_inputs.first());

        if let Some(dev) = active_in {
            if let Some(card_idx) = dev.card_index {
                view.selected_input_card_index.set(Some(card_idx));
            }
            view.main_in_device_icon
                .set_from_icon_name(Some(device_icon_name(dev, true)), gtk::IconSize::Menu);
            view.main_in_device_label.set_text(&dev.description);

            sync_volume_pair(
                &view.max_input_volume,
                &view.main_in_vol,
                &view.sub_in_vol,
                dev,
                true,
            );

            populate_profiles(
                &view.input_profile_combo,
                &view.input_profile_row,
                Some(&view.input_profile_empty_row),
                dev.card_index.or(view.selected_input_card_index.get()),
                &snap.cards,
            );
            view.input_test_row.show();

            if view.monitoring_active.get() {
                let current_mon = view.monitored_source.borrow().clone();
                if current_mon.as_deref() != Some(dev.name.as_str()) {
                    stop_mic_monitor(view);
                } else if dev.muted {
                    view.input_level_status.set_text("Muted");
                }
            }
        }
    }

    // --- Alert Volume ---
    if snap.alert.supported {
        view.alert_vol.row.show();
        view.alert_vol
            .scale
            .set_value(f64::from(snap.alert.volume_percent));
        view.alert_vol
            .label
            .set_text(&format!("{}%", snap.alert.volume_percent));
        view.alert_vol.mute_btn.set_active(snap.alert.muted);
        set_volume_icon(
            &view.alert_vol.icon,
            snap.alert.volume_percent,
            snap.alert.muted,
            false,
        );
    } else {
        view.alert_vol.row.hide();
    }

    view.updating.set(false);
}

fn reload_system_sounds(view: &Rc<SoundView>) {
    let cfg = sound_system::load_config();
    view.updating.set(true);

    view.event_sounds_row.set_visible(cfg.event_sounds_supported);
    view.event_sounds_switch.set_active(cfg.event_sounds_enabled);

    if cfg.themes.is_empty() {
        view.sound_theme_value.set_text("Unavailable");
        view.theme_card.hide();
        view.theme_empty.show();
    } else {
        let active_name = cfg
            .themes
            .iter()
            .find(|t| t.id == cfg.active_theme)
            .map_or("Default", |t| t.name.as_str());
        view.sound_theme_value.set_text(active_name);
        view.theme_card.show();
        view.theme_empty.hide();
        rebuild_theme_list(view, &cfg.themes, &cfg.active_theme);
    }

    view.updating.set(false);
}

fn rebuild_theme_list(view: &Rc<SoundView>, themes: &[SoundTheme], active_id: &str) {
    for child in view.theme_list.children() {
        view.theme_list.remove(&child);
    }

    for theme in themes {
        let row = gtk::ListBoxRow::new();
        row.set_activatable(true);
        row.set_widget_name(&theme.id);
        let hbox = row_hbox();

        let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
        let title = gtk::Label::new(Some(&theme.name));
        title.set_xalign(0.0);
        let desc = dim_label(&theme.description);
        text.pack_start(&title, false, false, 0);
        text.pack_start(&desc, false, false, 0);
        hbox.pack_start(&text, true, true, 0);

        if let Some(ref preview_path) = theme.preview_file {
            let preview_btn = gtk::Button::new();
            preview_btn.set_relief(gtk::ReliefStyle::None);
            preview_btn.set_valign(gtk::Align::Center);
            let is_playing = view.theme_previewer.playing_theme_id().as_deref() == Some(&theme.id);
            let icon_name = if is_playing {
                "media-playback-stop-symbolic"
            } else {
                "media-playback-start-symbolic"
            };
            preview_btn.set_tooltip_text(Some(if is_playing {
                "Stop preview"
            } else {
                "Preview sound theme"
            }));
            preview_btn.add(&gtk::Image::from_icon_name(Some(icon_name), gtk::IconSize::Menu));

            let v = view.clone();
            let tid = theme.id.clone();
            let path = preview_path.clone();
            preview_btn.connect_clicked(move |_| {
                v.theme_error_label.hide();
                if v.theme_previewer.playing_theme_id().as_deref() == Some(tid.as_str()) {
                    v.theme_previewer.stop();
                    reload_system_sounds(&v);
                    return;
                }
                let v_done = v.clone();
                if let Err(err) = v.theme_previewer.play(&tid, &path, move |err| {
                    if let Some(msg) = err {
                        v_done.theme_error_label.set_text(&msg);
                        v_done.theme_error_label.show();
                    }
                    reload_system_sounds(&v_done);
                }) {
                    v.theme_error_label.set_text(&err);
                    v.theme_error_label.show();
                } else {
                    reload_system_sounds(&v);
                }
            });
            hbox.pack_end(&preview_btn, false, false, 0);
        }

        if theme.id == active_id {
            let check = gtk::Image::from_icon_name(
                Some("object-select-symbolic"),
                gtk::IconSize::Menu,
            );
            hbox.pack_end(&check, false, false, 0);
        }

        row.add(&hbox);
        view.theme_list.add(&row);
    }

    view.theme_list.show_all();
}

fn sync_volume_pair(
    max_cell: &Cell<u32>,
    main_vc: &VolumeControls,
    sub_vc: &VolumeControls,
    dev: &AudioDevice,
    is_input: bool,
) {
    if dev.supports_volume {
        let max_vol = dev.max_volume_percent.max(100);
        let range_changed = max_cell.replace(max_vol) != max_vol;
        for vc in [main_vc, sub_vc] {
            vc.row.show();
            if range_changed {
                vc.scale.set_range(0.0, f64::from(max_vol));
                vc.scale.clear_marks();
                if max_vol > 100 {
                    vc.scale.add_mark(100.0, gtk::PositionType::Bottom, None);
                }
            }
            vc.scale.set_value(f64::from(dev.volume_percent));
            vc.label.set_text(&format!("{}%", dev.volume_percent));
            vc.mute_btn.set_sensitive(dev.supports_mute);
            vc.mute_btn.set_active(dev.muted);
            set_volume_icon(&vc.icon, dev.volume_percent, dev.muted, is_input);
        }
    } else {
        main_vc.row.hide();
        sub_vc.row.hide();
    }
}

fn fallback_card_index(cell: &Cell<Option<u32>>, cards: &[AudioCard]) -> Option<u32> {
    let idx = cell
        .get()
        .filter(|id| cards.iter().any(|c| c.index == *id))
        .or_else(|| {
            cards
                .iter()
                .find(|c| c.profiles.iter().filter(|p| p.available).count() > 1)
                .map(|c| c.index)
        });
    cell.set(idx);
    idx
}

fn rebuild_device_list(list: &gtk::ListBox, devices: &[AudioDevice], is_input: bool) {
    for child in list.children() {
        list.remove(&child);
    }

    let tooltip = if is_input {
        "Click to select this input device"
    } else {
        "Click to select this output device"
    };

    for dev in devices {
        let row = gtk::ListBoxRow::new();
        row.set_activatable(true);
        row.set_widget_name(&dev.id);
        row.set_tooltip_text(Some(tooltip));
        let hbox = row_hbox();

        let icon = gtk::Image::from_icon_name(
            Some(device_icon_name(dev, is_input)),
            gtk::IconSize::LargeToolbar,
        );
        hbox.pack_start(&icon, false, false, 0);

        let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
        let title = gtk::Label::new(Some(&dev.description));
        title.set_xalign(0.0);
        title.set_ellipsize(gtk::pango::EllipsizeMode::End);
        let sub = dim_label(&dev.subtitle());
        text.pack_start(&title, false, false, 0);
        text.pack_start(&sub, false, false, 0);
        hbox.pack_start(&text, true, true, 0);

        if dev.is_default {
            let check = gtk::Image::from_icon_name(
                Some("object-select-symbolic"),
                gtk::IconSize::Menu,
            );
            hbox.pack_end(&check, false, false, 0);
        }

        row.add(&hbox);
        list.add(&row);
    }

    list.show_all();
}

fn device_icon_name(dev: &AudioDevice, is_input: bool) -> &'static str {
    let preferred = dev.kind.symbolic_icon(is_input);
    if gtk::IconTheme::default()
        .as_ref()
        .is_some_and(|t| t.has_icon(preferred))
    {
        preferred
    } else if is_input {
        "audio-input-microphone-symbolic"
    } else {
        "audio-speakers-symbolic"
    }
}

fn populate_profiles(
    combo: &gtk::ComboBoxText,
    row: &gtk::ListBoxRow,
    empty_row: Option<&gtk::ListBoxRow>,
    card_index: Option<u32>,
    cards: &[AudioCard],
) -> bool {
    combo.remove_all();
    let available_profiles: Vec<_> = card_index
        .and_then(|idx| cards.iter().find(|c| c.index == idx))
        .map(|card| card.profiles.iter().filter(|p| p.available).collect())
        .unwrap_or_default();

    if available_profiles.len() <= 1 {
        row.hide();
        if let Some(empty) = empty_row {
            empty.show();
        }
        return false;
    }

    if let Some(empty) = empty_row {
        empty.hide();
    }
    for prof in available_profiles {
        combo.append(Some(&prof.name), &prof.description);
    }
    if let Some(active) = card_index
        .and_then(|idx| cards.iter().find(|c| c.index == idx))
        .and_then(|c| c.active_profile.as_deref())
    {
        combo.set_active_id(Some(active));
    }
    row.show();
    true
}

fn ensure_output_monitor(view: &Rc<SoundView>) {
    let Some(dev) = selected_output(view) else {
        stop_output_monitor(view);
        return;
    };
    let Some(mon_src) = dev.monitor_source_name else {
        stop_output_monitor(view);
        return;
    };
    if view.monitored_output_source.borrow().as_deref() == Some(mon_src.as_str()) {
        if dev.muted {
            view.output_level_bar.set_value(0.0);
            view.output_level_status.set_text("Muted");
        }
        return;
    }
    *view.monitored_output_source.borrow_mut() = Some(mon_src.clone());
    view.output_level_bar.set_value(0.0);
    view.output_level_status
        .set_text(if dev.muted { "Muted" } else { "No signal" });

    let v_level = view.clone();
    let v_err = view.clone();
    view.backend.start_output_monitor(
        &mon_src,
        Rc::new(move |level| {
            let muted = selected_output(&v_level).is_some_and(|d| d.muted);
            if muted {
                v_level.output_level_bar.set_value(0.0);
                v_level.output_level_status.set_text("Muted");
                return;
            }
            v_level.output_level_bar.set_value(f64::from(level));
            if level > 0.015 {
                v_level.output_level_status.set_text("Active");
            } else {
                v_level.output_level_status.set_text("No signal");
            }
        }),
        Rc::new(move |_err| {
            *v_err.monitored_output_source.borrow_mut() = None;
            v_err.output_level_bar.set_value(0.0);
            v_err.output_level_status.set_text("Unavailable");
        }),
    );
}

fn stop_output_monitor(view: &SoundView) {
    if view.monitored_output_source.borrow_mut().take().is_some() {
        view.backend.stop_output_monitor();
    }
    view.output_level_bar.set_value(0.0);
    view.output_level_status.set_text("No signal");
}

fn start_mic_monitor(view: &Rc<SoundView>) {
    let Some(dev) = selected_input(view) else {
        view.input_level_status.set_text("No input device");
        return;
    };
    view.input_error_label.hide();
    view.monitoring_active.set(true);
    *view.monitored_source.borrow_mut() = Some(dev.name.clone());
    view.input_test_btn.set_label("Stop Test");
    view.input_level_bar.set_value(0.0);
    view.input_level_status
        .set_text(if dev.muted { "Muted" } else { "No signal" });

    let v_level = view.clone();
    let v_err = view.clone();
    view.backend.start_input_monitor(
        &dev.name,
        Rc::new(move |level| {
            let muted = selected_input(&v_level).is_some_and(|d| d.muted);
            if muted {
                v_level.input_level_bar.set_value(0.0);
                v_level.input_level_status.set_text("Muted");
                return;
            }
            v_level.input_level_bar.set_value(f64::from(level));
            if level > 0.02 {
                v_level.input_level_status.set_text("Active");
            } else {
                v_level.input_level_status.set_text("No signal");
            }
        }),
        Rc::new(move |err| {
            v_err.monitoring_active.set(false);
            *v_err.monitored_source.borrow_mut() = None;
            v_err.input_test_btn.set_label("Test Microphone");
            v_err.input_level_bar.set_value(0.0);
            v_err.input_level_status.set_text("Unavailable");
            v_err.input_error_label.set_text(&err);
            v_err.input_error_label.show();
        }),
    );
}

fn stop_mic_monitor(view: &SoundView) {
    if view.monitoring_active.replace(false) {
        view.backend.stop_input_monitor();
    }
    *view.monitored_source.borrow_mut() = None;
    view.input_test_btn.set_label("Test Microphone");
    view.input_level_bar.set_value(0.0);
    view.input_level_status.set_text("Off");
}

fn stop_test(view: &SoundView) {
    *view.testing_sink.borrow_mut() = None;
    if view.backend.is_output_test_playing() {
        view.backend.stop_output_test();
    }
    view.output_test_btn.set_label("Test");
    view.output_test_status
        .set_text("Play a short test tone on the selected device");
}

fn set_volume_icon(icon_widget: &gtk::Image, percent: u32, muted: bool, is_input: bool) {
    let icon = if is_input {
        let preferred = if muted || percent == 0 {
            "microphone-sensitivity-muted-symbolic"
        } else if percent <= 33 {
            "microphone-sensitivity-low-symbolic"
        } else if percent <= 66 {
            "microphone-sensitivity-medium-symbolic"
        } else {
            "microphone-sensitivity-high-symbolic"
        };
        if gtk::IconTheme::default()
            .as_ref()
            .is_some_and(|t| t.has_icon(preferred))
        {
            preferred
        } else {
            "audio-input-microphone-symbolic"
        }
    } else if muted || percent == 0 {
        "audio-volume-muted-symbolic"
    } else if percent <= 33 {
        "audio-volume-low-symbolic"
    } else if percent <= 66 {
        "audio-volume-medium-symbolic"
    } else {
        "audio-volume-high-symbolic"
    };
    icon_widget.set_from_icon_name(Some(icon), gtk::IconSize::Menu);
}

fn format_balance(balance: f32) -> String {
    let pct = (balance * 100.0).round() as i32;
    if pct.abs() <= 2 {
        "Center".to_owned()
    } else if pct < 0 {
        format!("Left {}%", -pct)
    } else {
        format!("Right {pct}%")
    }
}

fn selected_output(view: &SoundView) -> Option<AudioDevice> {
    let snap = view.snapshot.borrow();
    snap.outputs
        .iter()
        .find(|d| d.is_default)
        .or_else(|| snap.outputs.first())
        .cloned()
}

fn selected_output_name(view: &SoundView) -> Option<String> {
    selected_output(view).map(|d| d.name)
}

fn selected_input(view: &SoundView) -> Option<AudioDevice> {
    let snap = view.snapshot.borrow();
    snap.inputs
        .iter()
        .find(|d| d.is_default)
        .or_else(|| snap.inputs.first())
        .cloned()
}

fn selected_input_name(view: &SoundView) -> Option<String> {
    selected_input(view).map(|d| d.name)
}

#[cfg(test)]
mod tests {
    use super::format_balance;

    #[test]
    fn balance_formatting() {
        assert_eq!(format_balance(0.0), "Center");
        assert_eq!(format_balance(0.01), "Center");
        assert_eq!(format_balance(-0.25), "Left 25%");
        assert_eq!(format_balance(0.4), "Right 40%");
    }
}
