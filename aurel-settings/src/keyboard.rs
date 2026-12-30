//! Keyboard page: Input Sources, Typing, and Keyboard Shortcuts.

use crate::pages::input_sources::InputSources;
use crate::pages::keyboard_config::{self};
use crate::pages::keyboard_shortcuts::KeyboardShortcutsPage;
use crate::pages::language::open_on_click;
use crate::pages::locale_lists::card;
use crate::widgets::{dim_label, ignore_scroll, PageHeader};
use gtk::glib;
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::rc::Rc;

struct TypingView {
    notice: gtk::Label,
    repeat_switch: gtk::Switch,
    delay_row: gtk::ListBoxRow,
    delay_scale: gtk::Scale,
    delay_label: gtk::Label,
    speed_row: gtk::ListBoxRow,
    speed_scale: gtk::Scale,
    speed_label: gtk::Label,
    updating: Cell<bool>,
    _watch: RefCell<Option<Box<dyn std::any::Any>>>,
}

pub fn build(page_body: &gtk::Box, page_header: PageHeader) {
    let stack = gtk::Stack::new();
    stack.set_transition_type(gtk::StackTransitionType::SlideLeftRight);
    stack.set_transition_duration(180);
    stack.set_vhomogeneous(false);
    let main = gtk::Box::new(gtk::Orientation::Vertical, 12);
    let add = gtk::Box::new(gtk::Orientation::Vertical, 12);
    let shortcuts_box = gtk::Box::new(gtk::Orientation::Vertical, 12);
    stack.add_named(&main, "main");
    stack.add_named(&add, "add-input");
    stack.add_named(&shortcuts_box, "shortcuts");
    page_body.pack_start(&stack, true, true, 0);

    // 1. Input Sources
    let input = InputSources::new(&main, &add, &page_header);
    {
        let input = input.clone();
        page_header.set_unsaved_guard("keyboard", Rc::new(move || input.dirty()));
    }
    {
        let input = input.clone();
        stack.connect_unmap(move |_| input.discard());
    }
    {
        let input = input.clone();
        main.connect_map(move |_| input.reload());
    }
    let add_row = input.add_row.clone();
    open_on_click(
        &add_row,
        "Add Input Source",
        "add-input",
        "main",
        &stack,
        &page_header,
        move || {
            input.open_add();
        },
    );

    // 2. Typing
    let typing = build_typing_section(&main);
    {
        let t = typing.clone();
        main.connect_map(move |_| reload_typing(&t));
    }

    // 3. Keyboard Shortcuts
    let shortcuts_page = KeyboardShortcutsPage::new(&shortcuts_box);
    let shortcuts_nav_list = build_shortcuts_nav(&main);
    {
        let sp = shortcuts_page.clone();
        let stack_ref = stack.clone();
        let header_ref = page_header.clone();
        shortcuts_nav_list.connect_row_activated(move |_, _| {
            let back_stack = stack_ref.clone();
            let sp_back = sp.clone();
            header_ref.show_subpage(
                "Keyboard Shortcuts",
                Rc::new(move || {
                    sp_back.cancel_recording();
                    back_stack.set_visible_child_name("main");
                }),
            );
            stack_ref.set_visible_child_name("shortcuts");
            sp.reload();
        });
    }
}

fn build_typing_section(parent: &gtk::Box) -> Rc<TypingView> {
    let title = gtk::Label::new(Some("Typing"));
    title.set_xalign(0.0);
    title.set_margin_top(12);
    title.style_context().add_class("row-title");
    parent.pack_start(&title, false, false, 0);

    let notice = dim_label("");
    notice.set_no_show_all(true);
    parent.pack_start(&notice, false, false, 0);

    let list = gtk::ListBox::new();
    list.set_selection_mode(gtk::SelectionMode::None);
    list.style_context().add_class("card-list");

    let repeat_switch = gtk::Switch::new();
    repeat_switch.set_valign(gtk::Align::Center);
    list.add(&switch_row(
        "Repeat Keys",
        "Key presses repeat when a key is held down",
        &repeat_switch,
    ));

    let (delay_row, delay_scale, delay_label) = slider_row(
        "Repeat Delay",
        100.0,
        1500.0,
        25.0,
        "500 ms",
    );
    list.add(&delay_row);

    let (speed_row, speed_scale, speed_label) = slider_row(
        "Repeat Speed",
        5.0,
        100.0,
        1.0,
        "25 chars/s",
    );
    list.add(&speed_row);

    let test_row = build_test_typing_row();
    list.add(&test_row);

    parent.pack_start(&card(&list), false, false, 0);

    let view = Rc::new(TypingView {
        notice,
        repeat_switch,
        delay_row,
        delay_scale,
        delay_label,
        speed_row,
        speed_scale,
        speed_label,
        updating: Cell::new(false),
        _watch: RefCell::new(None),
    });

    connect_typing_signals(&view);
    let v_watch = view.clone();
    *view._watch.borrow_mut() = keyboard_config::watch_xfconf_channel(
        "keyboards",
        Rc::new(move || reload_typing(&v_watch)),
    );
    reload_typing(&view);
    view
}

fn connect_typing_signals(view: &Rc<TypingView>) {
    {
        let v = view.clone();
        view.repeat_switch.connect_state_set(move |sw, active| {
            if v.updating.get() {
                return glib::Propagation::Proceed;
            }
            v.notice.hide();
            if let Err(err) = keyboard_config::set_repeat_enabled(active) {
                v.notice.set_text(&err);
                v.notice.show();
                v.updating.set(true);
                sw.set_active(!active);
                v.updating.set(false);
                return glib::Propagation::Stop;
            }
            v.delay_row.set_sensitive(active);
            v.speed_row.set_sensitive(active);
            glib::Propagation::Proceed
        });
    }

    {
        let v = view.clone();
        view.delay_scale.connect_value_changed(move |scale| {
            if v.updating.get() {
                return;
            }
            let ms = scale.value().round() as u32;
            v.delay_label.set_text(&format!("{ms} ms"));
            if let Err(err) = keyboard_config::set_repeat_delay(ms) {
                v.notice.set_text(&err);
                v.notice.show();
            } else {
                v.notice.hide();
            }
        });
    }

    {
        let v = view.clone();
        view.speed_scale.connect_value_changed(move |scale| {
            if v.updating.get() {
                return;
            }
            let cps = scale.value().round() as u32;
            v.speed_label.set_text(&format!("{cps} chars/s"));
            if let Err(err) = keyboard_config::set_repeat_rate(cps) {
                v.notice.set_text(&err);
                v.notice.show();
            } else {
                v.notice.hide();
            }
        });
    }
}

fn reload_typing(view: &Rc<TypingView>) {
    let cfg = keyboard_config::load_typing_config();
    view.updating.set(true);
    view.repeat_switch.set_sensitive(cfg.supported);
    view.repeat_switch.set_active(cfg.repeat_enabled);
    view.delay_row.set_sensitive(cfg.supported && cfg.repeat_enabled);
    view.speed_row.set_sensitive(cfg.supported && cfg.repeat_enabled);
    view.delay_scale.set_value(f64::from(cfg.delay_ms));
    view.delay_label.set_text(&format!("{} ms", cfg.delay_ms));
    view.speed_scale.set_value(f64::from(cfg.rate_cps));
    view.speed_label.set_text(&format!("{} chars/s", cfg.rate_cps));
    view.updating.set(false);
}

fn build_shortcuts_nav(parent: &gtk::Box) -> gtk::ListBox {
    let title = gtk::Label::new(Some("Keyboard Shortcuts"));
    title.set_xalign(0.0);
    title.set_margin_top(12);
    title.style_context().add_class("row-title");
    parent.pack_start(&title, false, false, 0);

    let list = gtk::ListBox::new();
    list.set_selection_mode(gtk::SelectionMode::None);
    list.style_context().add_class("card-list");

    let row = gtk::ListBoxRow::new();
    row.set_activatable(true);
    let hbox = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    hbox.set_margin_start(14);
    hbox.set_margin_end(14);
    hbox.set_margin_top(10);
    hbox.set_margin_bottom(10);

    let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
    let lbl = gtk::Label::new(Some("Keyboard Shortcuts"));
    lbl.set_xalign(0.0);
    let sub = dim_label("View and customize XFCE keyboard shortcuts");
    text.pack_start(&lbl, false, false, 0);
    text.pack_start(&sub, false, false, 0);
    hbox.pack_start(&text, true, true, 0);

    let arrow = gtk::Image::from_icon_name(Some("go-next-symbolic"), gtk::IconSize::Menu);
    hbox.pack_end(&arrow, false, false, 0);
    row.add(&hbox);
    list.add(&row);

    parent.pack_start(&card(&list), false, false, 0);
    list
}

fn switch_row(title: &str, subtitle: &str, switch: &gtk::Switch) -> gtk::ListBoxRow {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let hbox = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    hbox.set_margin_start(14);
    hbox.set_margin_end(14);
    hbox.set_margin_top(10);
    hbox.set_margin_bottom(10);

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

fn slider_row(
    title: &str,
    min: f64,
    max: f64,
    step: f64,
    initial_text: &str,
) -> (gtk::ListBoxRow, gtk::Scale, gtk::Label) {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let hbox = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    hbox.set_margin_start(14);
    hbox.set_margin_end(14);
    hbox.set_margin_top(10);
    hbox.set_margin_bottom(10);

    let title_lbl = gtk::Label::new(Some(title));
    title_lbl.set_xalign(0.0);
    title_lbl.set_width_chars(14);
    hbox.pack_start(&title_lbl, false, false, 0);

    let scale = gtk::Scale::with_range(gtk::Orientation::Horizontal, min, max, step);
    scale.set_draw_value(false);
    scale.set_hexpand(true);
    ignore_scroll(&scale);
    hbox.pack_start(&scale, true, true, 0);

    let val_lbl = gtk::Label::new(Some(initial_text));
    val_lbl.set_width_chars(10);
    val_lbl.set_xalign(1.0);
    val_lbl.style_context().add_class("dim-label");
    hbox.pack_end(&val_lbl, false, false, 0);

    row.add(&hbox);
    (row, scale, val_lbl)
}

fn build_test_typing_row() -> gtk::ListBoxRow {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let hbox = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    hbox.set_margin_start(14);
    hbox.set_margin_end(14);
    hbox.set_margin_top(10);
    hbox.set_margin_bottom(10);

    let title_lbl = gtk::Label::new(Some("Test Your Settings"));
    title_lbl.set_xalign(0.0);
    hbox.pack_start(&title_lbl, false, false, 0);

    let entry = gtk::Entry::new();
    entry.set_placeholder_text(Some("Hold down a key here to test repeat…"));
    entry.set_hexpand(true);
    hbox.pack_start(&entry, true, true, 0);

    let clear_btn = gtk::Button::with_label("Clear");
    clear_btn.set_valign(gtk::Align::Center);
    let entry_ref = entry.clone();
    clear_btn.connect_clicked(move |_| {
        entry_ref.set_text("");
        entry_ref.grab_focus();
    });
    hbox.pack_end(&clear_btn, false, false, 0);

    row.add(&hbox);
    row
}
