use crate::pages::datetime_config::{self, ClockFormat, DateTimeStatus, TimeZoneEntry};
use crate::widgets::{dim_label, prevent_spin_wheel_change, PageHeader};
use gtk::glib;
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::rc::Rc;

pub fn build(page_body: &gtk::Box, page_header: PageHeader) {
    let content_stack = gtk::Stack::new();
    content_stack.set_transition_type(gtk::StackTransitionType::SlideLeftRight);
    content_stack.set_transition_duration(180);
    content_stack.set_vhomogeneous(false);

    let body = gtk::Box::new(gtk::Orientation::Vertical, 6);
    let tz_subpage = gtk::Box::new(gtk::Orientation::Vertical, 12);
    content_stack.add_named(&body, "main");
    content_stack.add_named(&tz_subpage, "timezones");
    page_body.pack_start(&content_stack, true, true, 0);

    let clock_format = Rc::new(Cell::new(ClockFormat::load()));
    let state = Rc::new(RefCell::new(datetime_config::status()));
    let updating_switch = Rc::new(Cell::new(false));
    let busy = Rc::new(Cell::new(false));

    // --- Section A: Date & Time Hero Clock ---
    let hero_frame = card();
    hero_frame.set_margin_top(6);

    let hero = gtk::Box::new(gtk::Orientation::Vertical, 4);
    hero.set_halign(gtk::Align::Center);
    hero.set_margin_top(26);
    hero.set_margin_bottom(26);
    hero.set_margin_start(24);
    hero.set_margin_end(24);

    let time_label = gtk::Label::new(None);
    time_label.set_xalign(0.5);
    time_label.style_context().add_class("datetime-clock-time");
    hero.pack_start(&time_label, false, false, 0);

    let date_label = gtk::Label::new(None);
    date_label.set_xalign(0.5);
    date_label.style_context().add_class("datetime-clock-date");
    hero.pack_start(&date_label, false, false, 0);

    let meta_badge = gtk::Label::new(None);
    meta_badge.set_xalign(0.5);
    meta_badge.set_margin_top(6);
    meta_badge.style_context().add_class("about-badge");
    hero.pack_start(&meta_badge, false, false, 0);

    hero_frame.add(&hero);
    body.pack_start(&hero_frame, false, false, 0);

    // Date & Time controls card
    section_heading(&body, "Date & Time");
    let dt_frame = card();
    let dt_box = gtk::Box::new(gtk::Orientation::Vertical, 0);
    dt_box.set_margin_start(4);
    dt_box.set_margin_end(4);
    dt_box.set_margin_top(4);
    dt_box.set_margin_bottom(4);

    let ntp_switch = gtk::Switch::new();
    ntp_switch.set_valign(gtk::Align::Center);
    let ntp_spinner = gtk::Spinner::new();
    ntp_spinner.set_no_show_all(true);
    let ntp_controls = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    ntp_controls.set_valign(gtk::Align::Center);
    ntp_controls.pack_start(&ntp_spinner, false, false, 0);
    ntp_controls.pack_start(&ntp_switch, false, false, 0);

    dt_box.pack_start(
        &setting_row(
            "Automatic Date & Time",
            Some("Synchronize the system clock using the configured time service."),
            &ntp_controls,
        ),
        false,
        false,
        0,
    );
    dt_box.pack_start(&gtk::Separator::new(gtk::Orientation::Horizontal), false, false, 0);

    let set_time_btn = gtk::ToggleButton::with_label("Set Date & Time");
    set_time_btn.set_valign(gtk::Align::Center);
    dt_box.pack_start(
        &setting_row(
            "Manual Date & Time",
            Some("Available when automatic synchronization is turned off."),
            &set_time_btn,
        ),
        false,
        false,
        0,
    );

    let manual = build_manual_time_panel();
    dt_box.pack_start(&manual.revealer, false, false, 0);

    dt_frame.add(&dt_box);
    body.pack_start(&dt_frame, false, false, 0);

    let dt_status = status_label();
    body.pack_start(&dt_status, false, false, 0);

    // --- Section B: Time Zone ---
    section_heading(&body, "Time Zone");
    let tz_frame = card();
    let tz_box = gtk::Box::new(gtk::Orientation::Vertical, 0);
    tz_box.set_margin_start(4);
    tz_box.set_margin_end(4);
    tz_box.set_margin_top(4);
    tz_box.set_margin_bottom(4);

    let tz_change_btn = gtk::Button::with_label("Change…");
    tz_change_btn.set_valign(gtk::Align::Center);

    let tz_title_label = gtk::Label::new(Some("Time Zone"));
    tz_title_label.set_xalign(0.0);
    tz_title_label.style_context().add_class("row-title");
    let tz_subtitle_label = gtk::Label::new(None);
    tz_subtitle_label.set_xalign(0.0);
    tz_subtitle_label.style_context().add_class("dim-label");
    let tz_text = gtk::Box::new(gtk::Orientation::Vertical, 2);
    tz_text.pack_start(&tz_title_label, false, false, 0);
    tz_text.pack_start(&tz_subtitle_label, false, false, 0);

    let tz_row = gtk::Box::new(gtk::Orientation::Horizontal, 16);
    tz_row.set_margin_start(14);
    tz_row.set_margin_end(14);
    tz_row.set_margin_top(12);
    tz_row.set_margin_bottom(12);
    tz_row.pack_start(&tz_text, true, true, 0);
    tz_row.pack_end(&tz_change_btn, false, false, 0);
    tz_box.pack_start(&tz_row, false, false, 0);

    tz_frame.add(&tz_box);
    body.pack_start(&tz_frame, false, false, 0);

    let auto_tz_note = dim_label(
        "Automatic time zone detection is not available on this system (requires GeoClue2).",
    );
    auto_tz_note.set_margin_top(4);
    auto_tz_note.set_no_show_all(true);
    body.pack_start(&auto_tz_note, false, false, 0);

    let tz_status = status_label();
    body.pack_start(&tz_status, false, false, 0);

    // --- Section C: Clock Format ---
    section_heading(&body, "Clock Format");
    let fmt_frame = card();
    let fmt_box = gtk::Box::new(gtk::Orientation::Vertical, 0);
    fmt_box.set_margin_start(4);
    fmt_box.set_margin_end(4);
    fmt_box.set_margin_top(4);
    fmt_box.set_margin_bottom(4);

    let fmt_group = gtk::Box::new(gtk::Orientation::Horizontal, 0);
    fmt_group.style_context().add_class("linked");
    fmt_group.set_valign(gtk::Align::Center);
    let btn_24h = gtk::RadioButton::with_label("24-hour");
    btn_24h.set_mode(false);
    let btn_12h = gtk::RadioButton::with_label_from_widget(&btn_24h, "12-hour");
    btn_12h.set_mode(false);
    fmt_group.pack_start(&btn_24h, false, false, 0);
    fmt_group.pack_start(&btn_12h, false, false, 0);

    {
        let (btn_24h, btn_12h) = (btn_24h.clone(), btn_12h.clone());
        page_body.connect_map(move |_| match ClockFormat::load() {
            ClockFormat::Hour24 => btn_24h.set_active(true),
            ClockFormat::Hour12 => btn_12h.set_active(true),
        });
    }
    match clock_format.get() {
        ClockFormat::Hour24 => btn_24h.set_active(true),
        ClockFormat::Hour12 => btn_12h.set_active(true),
    }

    fmt_box.pack_start(
        &setting_row(
            "Clock Format",
            Some("Applies to the clock display in Aurel Settings."),
            &fmt_group,
        ),
        false,
        false,
        0,
    );
    fmt_frame.add(&fmt_box);
    body.pack_start(&fmt_frame, false, false, 0);

    let fmt_note = dim_label(
        "This preference affects Aurel Settings only and does not modify the XFCE Panel clock plugin.",
    );
    fmt_note.set_margin_top(4);
    body.pack_start(&fmt_note, false, false, 0);

    let fmt_status = status_label();
    body.pack_start(&fmt_status, false, false, 0);

    // --- Time Zone subpage: current time zone card (sits above the search) ---
    let current_frame = card();
    current_frame.set_margin_top(6);
    let current_row = gtk::Box::new(gtk::Orientation::Horizontal, 16);
    current_row.set_margin_start(18);
    current_row.set_margin_end(18);
    current_row.set_margin_top(14);
    current_row.set_margin_bottom(14);

    let current_text = gtk::Box::new(gtk::Orientation::Vertical, 2);
    let current_caption = dim_label("Current Time Zone");
    current_caption.set_xalign(0.0);
    let current_name = gtk::Label::new(None);
    current_name.set_xalign(0.0);
    current_name.set_line_wrap(true);
    current_name.style_context().add_class("row-title");
    let current_detail = gtk::Label::new(None);
    current_detail.set_xalign(0.0);
    current_detail.set_line_wrap(true);
    current_detail.style_context().add_class("dim-label");
    current_text.pack_start(&current_caption, false, false, 0);
    current_text.pack_start(&current_name, false, false, 0);
    current_text.pack_start(&current_detail, false, false, 0);

    let current_time = gtk::Label::new(None);
    current_time.set_valign(gtk::Align::Center);
    current_time.style_context().add_class("datetime-zone-time");

    current_row.pack_start(&current_text, true, true, 0);
    current_row.pack_end(&current_time, false, false, 0);
    current_frame.add(&current_row);
    tz_subpage.pack_start(&current_frame, false, false, 0);

    // --- Helper closures ---
    let refresh_clock: Rc<dyn Fn()> = {
        let time_label = time_label.clone();
        let date_label = date_label.clone();
        let current_time = current_time.clone();
        let meta_badge = meta_badge.clone();
        let clock_format = clock_format.clone();
        let state = state.clone();
        Rc::new(move || {
            let fmt = clock_format.get();
            let st = state.borrow();
            let tz = glib::TimeZone::new(Some(&st.timezone));
            let now = glib::DateTime::now(&tz)
                .or_else(|_| glib::DateTime::now_local())
                .ok();
            if let Some(dt) = now {
                time_label.set_text(&fmt.format_time(&dt));
                current_time.set_text(&fmt.format_time(&dt));
                date_label.set_text(&fmt.format_date(&dt));
            } else {
                time_label.set_text("--:--:--");
                current_time.set_text("--:--:--");
                date_label.set_text("Unavailable");
            }
            let sync_label = if !st.timedated_available {
                "Read-only"
            } else if st.ntp_enabled && st.ntp_synchronized {
                "Synchronized"
            } else if st.ntp_enabled {
                "Automatic"
            } else {
                "Manual"
            };
            meta_badge.set_text(&format!("{}  ·  {sync_label}", st.timezone));
        })
    };

    let apply_status_to_ui: Rc<dyn Fn(&DateTimeStatus)> = {
        let ntp_switch = ntp_switch.clone();
        let set_time_btn = set_time_btn.clone();
        let tz_title_label = tz_title_label.clone();
        let tz_subtitle_label = tz_subtitle_label.clone();
        let tz_change_btn = tz_change_btn.clone();
        let auto_tz_note = auto_tz_note.clone();
        let dt_status = dt_status.clone();
        let updating_switch = updating_switch.clone();
        let busy = busy.clone();
        let refresh_clock = refresh_clock.clone();
        Rc::new(move |st: &DateTimeStatus| {
            updating_switch.set(true);
            ntp_switch.set_active(st.ntp_enabled);
            updating_switch.set(false);

            let is_busy = busy.get();
            ntp_switch.set_sensitive(st.timedated_available && st.can_ntp && !is_busy);
            let can_set_manual = st.timedated_available && !st.ntp_enabled;
            set_time_btn.set_sensitive(can_set_manual && !is_busy);
            if !can_set_manual {
                // Collapse the manual editor when it no longer applies.
                set_time_btn.set_active(false);
            }
            tz_change_btn.set_sensitive(st.timedated_available && !is_busy);

            let entry = datetime_config::describe_timezone(&st.timezone);
            tz_title_label.set_text(&entry.display_name());
            tz_subtitle_label.set_text(&format!("{}  ·  {}", entry.id, entry.offset_label));
            current_name.set_text(&entry.display_name());
            current_detail.set_text(&format!("{}  ·  {}", entry.id, entry.offset_label));

            if st.auto_timezone_supported {
                auto_tz_note.hide();
            } else {
                auto_tz_note.show();
            }

            if let Some(ref err) = st.error {
                set_status(&dt_status, err, StatusKind::Warning);
            } else if st.timedated_available && !st.can_ntp {
                set_status(
                    &dt_status,
                    "No time synchronization service (NTP) is available on this system.",
                    StatusKind::Warning,
                );
            }
            refresh_clock();
        })
    };

    // Initial render
    apply_status_to_ui(&state.borrow().clone());

    // Live clock update every second (stops automatically when widget is destroyed)
    {
        let time_weak = time_label.downgrade();
        let refresh_clock = refresh_clock.clone();
        glib::timeout_add_seconds_local(1, move || {
            if time_weak.upgrade().is_none() {
                return glib::ControlFlow::Break;
            }
            refresh_clock();
            glib::ControlFlow::Continue
        });
    }

    // Periodic background refresh for external system changes (every 15 seconds)
    {
        let time_weak = time_label.downgrade();
        let state = state.clone();
        let apply_status_to_ui = apply_status_to_ui.clone();
        let busy = busy.clone();
        glib::timeout_add_seconds_local(15, move || {
            if time_weak.upgrade().is_none() {
                return glib::ControlFlow::Break;
            }
            if busy.get() {
                return glib::ControlFlow::Continue;
            }
            let state = state.clone();
            let apply_status_to_ui = apply_status_to_ui.clone();
            crate::widgets::spawn_async(datetime_config::status, move |st| {
                *state.borrow_mut() = st.clone();
                apply_status_to_ui(&st);
            });
            glib::ControlFlow::Continue
        });
    }

    // --- NTP Switch handler ---
    {
        let state = state.clone();
        let updating_switch = updating_switch.clone();
        let busy = busy.clone();
        let ntp_spinner = ntp_spinner.clone();
        let dt_status = dt_status.clone();
        let apply_status_to_ui = apply_status_to_ui.clone();
        ntp_switch.connect_state_set(move |switch, requested| {
            if updating_switch.get() {
                return glib::Propagation::Proceed;
            }
            if busy.get() {
                return glib::Propagation::Stop;
            }
            busy.set(true);
            switch.set_sensitive(false);
            ntp_spinner.show();
            ntp_spinner.start();
            clear_status(&dt_status);

            let state = state.clone();
            let busy = busy.clone();
            let ntp_spinner = ntp_spinner.clone();
            let dt_status = dt_status.clone();
            let apply_status_to_ui = apply_status_to_ui.clone();
            crate::widgets::spawn_async(
                move || {
                    let res = datetime_config::set_ntp(requested);
                    let fresh = datetime_config::status();
                    (res, fresh)
                },
                move |(res, fresh)| {
                    ntp_spinner.stop();
                    ntp_spinner.hide();
                    busy.set(false);
                    *state.borrow_mut() = fresh.clone();
                    apply_status_to_ui(&fresh);
                    match res {
                        Ok(()) => set_status(
                            &dt_status,
                            if requested {
                                "Automatic date and time enabled."
                            } else {
                                "Automatic date and time disabled."
                            },
                            StatusKind::Ok,
                        ),
                        Err(err) => set_status(&dt_status, &err, StatusKind::Error),
                    }
                },
            );
            glib::Propagation::Stop
        });
    }

    // --- Manual Date & Time inline editor ---
    {
        let manual = manual.clone();
        let state = state.clone();
        set_time_btn.connect_toggled(move |btn| {
            if btn.is_active() {
                // Start from the current time every time the editor is opened.
                manual.load_now(&state.borrow().timezone);
            }
            manual.revealer.set_reveal_child(btn.is_active());
        });
    }
    {
        let set_time_btn = set_time_btn.clone();
        manual
            .cancel_btn
            .connect_clicked(move |_| set_time_btn.set_active(false));
    }
    {
        let panel = manual.clone();
        let set_time_btn = set_time_btn.clone();
        let ntp_switch = ntp_switch.clone();
        let state = state.clone();
        let busy = busy.clone();
        let dt_status = dt_status.clone();
        let apply_status_to_ui = apply_status_to_ui.clone();
        manual.apply_btn.connect_clicked(move |_| {
            if busy.get() {
                return;
            }
            let (y, m, d, h, min, s) = panel.values();
            busy.set(true);
            panel.revealer.set_sensitive(false);
            set_time_btn.set_sensitive(false);
            ntp_switch.set_sensitive(false);
            clear_status(&dt_status);

            let panel = panel.clone();
            let set_time_btn = set_time_btn.clone();
            let state = state.clone();
            let busy = busy.clone();
            let dt_status = dt_status.clone();
            let apply_status_to_ui = apply_status_to_ui.clone();
            crate::widgets::spawn_async(
                move || {
                    let res = datetime_config::set_time_manual(y, m, d, h, min, s);
                    let fresh = datetime_config::status();
                    (res, fresh)
                },
                move |(res, fresh)| {
                    busy.set(false);
                    panel.revealer.set_sensitive(true);
                    *state.borrow_mut() = fresh.clone();
                    apply_status_to_ui(&fresh);
                    match res {
                        Ok(()) => {
                            set_time_btn.set_active(false);
                            set_status(&dt_status, "System date and time updated.", StatusKind::Ok);
                        }
                        // Keep the editor open so the user can retry.
                        Err(err) => set_status(&dt_status, &err, StatusKind::Error),
                    }
                },
            );
        });
    }

    // --- Build Time Zone subpage (collapsible regions, lazy row creation) ---
    let tz_search = gtk::SearchEntry::new();
    tz_search.set_placeholder_text(Some("Search city, region, or UTC offset…"));
    tz_subpage.pack_start(&tz_search, false, false, 0);

    let tz_groups_box = gtk::Box::new(gtk::Orientation::Vertical, 10);
    tz_subpage.pack_start(&tz_groups_box, true, true, 0);

    let tz_groups: Rc<RefCell<Vec<RegionGroup>>> = Rc::new(RefCell::new(Vec::new()));
    let tz_loaded = Rc::new(Cell::new(false));

    // Shared callback when a city row is clicked/activated
    let on_select_tz: Rc<dyn Fn(String)> = {
        let state = state.clone();
        let busy = busy.clone();
        let tz_status = tz_status.clone();
        let apply_status_to_ui = apply_status_to_ui.clone();
        let page_header = page_header.clone();
        Rc::new(move |new_tz: String| {
            if busy.get() {
                return;
            }
            let current_tz = state.borrow().timezone.clone();
            page_header.back_from_subpage();
            if new_tz.is_empty() || new_tz == current_tz {
                return;
            }

            busy.set(true);
            clear_status(&tz_status);
            let tz_clone = new_tz.clone();
            let state = state.clone();
            let busy = busy.clone();
            let tz_status = tz_status.clone();
            let apply_status_to_ui = apply_status_to_ui.clone();
            crate::widgets::spawn_async(
                move || {
                    let res = datetime_config::set_timezone(&tz_clone);
                    let fresh = datetime_config::status();
                    (res, fresh)
                },
                move |(res, fresh)| {
                    busy.set(false);
                    *state.borrow_mut() = fresh.clone();
                    apply_status_to_ui(&fresh);
                    match res {
                        Ok(()) => set_status(
                            &tz_status,
                            &format!("Time zone changed to {new_tz}."),
                            StatusKind::Ok,
                        ),
                        Err(err) => set_status(&tz_status, &err, StatusKind::Error),
                    }
                },
            );
        })
    };

    // Live search across all regions (auto-expands matching regions, hides non-matching)
    {
        let tz_groups = tz_groups.clone();
        let state = state.clone();
        let on_select_tz = on_select_tz.clone();
        tz_search.connect_search_changed(move |entry| {
            let query = entry.text().trim().to_lowercase();
            let current_tz = state.borrow().timezone.clone();
            let groups = tz_groups.borrow();
            for group in groups.iter() {
                if query.is_empty() {
                    group.card.show();
                    group.expander.set_expanded(false);
                    if group.populated.get() {
                        group.list.invalidate_filter();
                    }
                    continue;
                }
                let has_match = group
                    .haystacks
                    .iter()
                    .any(|(_, haystack)| haystack.contains(&query));
                if has_match {
                    group.ensure_populated(&current_tz, &on_select_tz);
                    group.list.invalidate_filter();
                    group.card.show();
                    group.expander.set_expanded(true);
                } else {
                    group.card.hide();
                    group.expander.set_expanded(false);
                }
            }
        });
    }

    // --- Open Time Zone subpage on Change… ---
    {
        let state = state.clone();
        let busy = busy.clone();
        let tz_status = tz_status.clone();
        let tz_groups_box = tz_groups_box.clone();
        let tz_groups = tz_groups.clone();
        let tz_loaded = tz_loaded.clone();
        let tz_search = tz_search.clone();
        let content_stack = content_stack.clone();
        let page_header = page_header.clone();
        let on_select_tz = on_select_tz.clone();
        tz_change_btn.connect_clicked(move |_| {
            if busy.get() {
                return;
            }
            let current_tz = state.borrow().timezone.clone();
            if !tz_loaded.get() {
                let entries = match datetime_config::list_timezones() {
                    Ok(list) => list,
                    Err(err) => {
                        set_status(&tz_status, &err, StatusKind::Error);
                        return;
                    }
                };
                build_timezone_regions(
                    &tz_groups_box,
                    &tz_groups,
                    entries,
                    &tz_search,
                    &state,
                    &on_select_tz,
                );
                tz_loaded.set(true);
            } else {
                for group in tz_groups.borrow().iter() {
                    group.card.show();
                    group.expander.set_expanded(false);
                    if group.populated.get() {
                        group.refresh_selection(&current_tz);
                    }
                }
            }
            tz_search.set_text("");

            let stack_for_back = content_stack.clone();
            page_header.show_subpage(
                "Time Zone",
                Rc::new(move || {
                    stack_for_back.set_visible_child_name("main");
                }),
            );
            content_stack.set_visible_child_name("timezones");
            tz_search.grab_focus();
        });
    }

    // --- Clock Format selector ---
    {
        let clock_format = clock_format.clone();
        let refresh_clock = refresh_clock.clone();
        let fmt_status = fmt_status.clone();
        btn_24h.connect_toggled(move |btn| {
            if !btn.is_active() {
                return;
            }
            clock_format.set(ClockFormat::Hour24);
            refresh_clock();
            // Showing the effective format must not turn Automatic into an override.
            if ClockFormat::load() == ClockFormat::Hour24 {
                return;
            }
            match ClockFormat::Hour24.save() {
                Ok(()) => clear_status(&fmt_status),
                Err(err) => set_status(&fmt_status, &err, StatusKind::Error),
            }
        });
    }
    {
        let clock_format = clock_format.clone();
        let refresh_clock = refresh_clock.clone();
        let fmt_status = fmt_status.clone();
        btn_12h.connect_toggled(move |btn| {
            if !btn.is_active() {
                return;
            }
            clock_format.set(ClockFormat::Hour12);
            refresh_clock();
            // Showing the effective format must not turn Automatic into an override.
            if ClockFormat::load() == ClockFormat::Hour12 {
                return;
            }
            match ClockFormat::Hour12.save() {
                Ok(()) => clear_status(&fmt_status),
                Err(err) => set_status(&fmt_status, &err, StatusKind::Error),
            }
        });
    }
}

#[derive(Clone)]
struct ManualTimePanel {
    revealer: gtk::Revealer,
    date_picker: DatePicker,
    hour_spin: gtk::SpinButton,
    min_spin: gtk::SpinButton,
    sec_spin: gtk::SpinButton,
    cancel_btn: gtk::Button,
    apply_btn: gtk::Button,
}

impl ManualTimePanel {
    fn load_now(&self, tz_id: &str) {
        let tz = glib::TimeZone::new(Some(tz_id));
        let Ok(now) = glib::DateTime::now(&tz).or_else(|_| glib::DateTime::now_local()) else {
            return;
        };
        self.date_picker
            .select(now.year(), now.month(), now.day_of_month());
        self.hour_spin.set_value(now.hour() as f64);
        self.min_spin.set_value(now.minute() as f64);
        self.sec_spin.set_value(now.second() as f64);
    }

    fn values(&self) -> (i32, i32, i32, i32, i32, i32) {
        // Commit any text still being typed into the spin buttons.
        for spin in [&self.hour_spin, &self.min_spin, &self.sec_spin] {
            spin.update();
        }
        let (year, month, day) = self.date_picker.selected.get();
        (
            year,
            month,
            day,
            self.hour_spin.value_as_int(),
            self.min_spin.value_as_int(),
            self.sec_spin.value_as_int(),
        )
    }
}

fn build_manual_time_panel() -> ManualTimePanel {
    let revealer = gtk::Revealer::new();
    revealer.set_transition_type(gtk::RevealerTransitionType::SlideDown);
    revealer.set_transition_duration(180);

    let outer = gtk::Box::new(gtk::Orientation::Vertical, 0);
    outer.pack_start(&gtk::Separator::new(gtk::Orientation::Horizontal), false, false, 0);

    let content = gtk::Box::new(gtk::Orientation::Vertical, 12);
    content.set_margin_start(14);
    content.set_margin_end(14);
    content.set_margin_top(12);
    content.set_margin_bottom(12);

    let date_picker = DatePicker::new();
    content.pack_start(&date_picker.root, false, false, 0);

    let time_box = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    time_box.set_halign(gtk::Align::Center);

    let spin = |max: f64, page: f64| {
        let adj = gtk::Adjustment::new(0.0, 0.0, max, 1.0, page, 0.0);
        let sp = gtk::SpinButton::new(Some(&adj), 1.0, 0);
        crate::widgets::ignore_scroll(&sp);
        sp.set_numeric(true);
        sp.set_wrap(true);
        sp.set_width_chars(3);
        prevent_spin_wheel_change(&sp);
        sp
    };
    let hour_spin = spin(23.0, 1.0);
    let min_spin = spin(59.0, 5.0);
    let sec_spin = spin(59.0, 5.0);

    time_box.pack_start(&gtk::Label::new(Some("Time:")), false, false, 4);
    time_box.pack_start(&hour_spin, false, false, 0);
    time_box.pack_start(&gtk::Label::new(Some(":")), false, false, 0);
    time_box.pack_start(&min_spin, false, false, 0);
    time_box.pack_start(&gtk::Label::new(Some(":")), false, false, 0);
    time_box.pack_start(&sec_spin, false, false, 0);
    content.pack_start(&time_box, false, false, 0);

    let actions = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    actions.set_halign(gtk::Align::End);
    let cancel_btn = gtk::Button::with_label("Cancel");
    let apply_btn = gtk::Button::with_label("Apply");
    apply_btn.style_context().add_class("suggested-action");
    actions.pack_start(&cancel_btn, false, false, 0);
    actions.pack_start(&apply_btn, false, false, 0);
    content.pack_start(&actions, false, false, 0);

    outer.pack_start(&content, false, false, 0);
    revealer.add(&outer);

    ManualTimePanel {
        revealer,
        date_picker,
        hour_spin,
        min_spin,
        sec_spin,
        cancel_btn,
        apply_btn,
    }
}

/// Month grid made of real buttons, so every target is large and clickable.
#[derive(Clone)]
struct DatePicker {
    root: gtk::Box,
    month_label: gtk::Label,
    year_label: gtk::Label,
    days: Rc<Vec<gtk::Button>>,
    weekdays: Rc<Vec<gtk::Label>>,
    /// Date shown by each button in `days`, as (year, month, day).
    cells: Rc<RefCell<Vec<(i32, i32, i32)>>>,
    selected: Rc<Cell<(i32, i32, i32)>>,
}

impl DatePicker {
    fn new() -> Self {
        let root = gtk::Box::new(gtk::Orientation::Vertical, 8);
        let header = gtk::Box::new(gtk::Orientation::Horizontal, 12);

        let nav = |width: i32| {
            let row = gtk::Box::new(gtk::Orientation::Horizontal, 6);
            let label = gtk::Label::new(None);
            label.set_width_chars(width);
            label.style_context().add_class("row-title");
            let button = |icon: &str| {
                let button = gtk::Button::from_icon_name(Some(icon), gtk::IconSize::Button);
                button.set_size_request(40, 40);
                button
            };
            let previous = button("go-previous-symbolic");
            let next = button("go-next-symbolic");
            row.pack_start(&previous, false, false, 0);
            row.pack_start(&label, false, false, 0);
            row.pack_start(&next, false, false, 0);
            (row, label, previous, next)
        };
        let (month_row, month_label, prev_month, next_month) = nav(10);
        let (year_row, year_label, prev_year, next_year) = nav(5);
        header.pack_start(&month_row, false, false, 0);
        header.pack_end(&year_row, false, false, 0);
        root.pack_start(&header, false, false, 0);

        let grid = gtk::Grid::new();
        grid.set_column_homogeneous(true);
        grid.set_row_spacing(2);
        grid.set_column_spacing(2);
        // Named in `refresh`, which knows the first day of the week.
        let weekdays: Vec<gtk::Label> = (0..7)
            .map(|column| {
                let label = dim_label_centered("");
                grid.attach(&label, column, 0, 1, 1);
                label
            })
            .collect();
        let days: Vec<gtk::Button> = (0..42)
            .map(|index| {
                let button = gtk::Button::with_label("");
                button.set_size_request(-1, 40);
                button.set_hexpand(true);
                grid.attach(&button, index % 7, index / 7 + 1, 1, 1);
                button
            })
            .collect();
        root.pack_start(&grid, false, false, 0);

        let picker = DatePicker {
            root,
            month_label,
            year_label,
            days: Rc::new(days),
            weekdays: Rc::new(weekdays),
            cells: Rc::new(RefCell::new(Vec::new())),
            selected: Rc::new(Cell::new((2000, 1, 1))),
        };

        for (button, delta) in [
            (prev_month, -1),
            (next_month, 1),
            (prev_year, -12),
            (next_year, 12),
        ] {
            let picker = picker.clone();
            button.connect_clicked(move |_| picker.shift_months(delta));
        }
        for (index, button) in picker.days.iter().enumerate() {
            let selected = picker.selected.clone();
            let picker = picker.clone();
            button.connect_clicked(move |_| {
                let date = picker.cells.borrow().get(index).copied();
                if let Some(date) = date {
                    selected.set(date);
                    picker.refresh();
                }
            });
        }

        picker
    }

    fn select(&self, year: i32, month: i32, day: i32) {
        self.selected.set((year, month, day));
        self.refresh();
    }

    /// Moves by `delta` months, keeping the selected day when possible.
    fn shift_months(&self, delta: i32) {
        let (year, month, day) = self.selected.get();
        let total = year * 12 + (month - 1) + delta;
        let (year, month) = (total.div_euclid(12), total.rem_euclid(12) + 1);
        // Clamp e.g. 31 January to the last day of February.
        let last_day = (28..=31)
            .rev()
            .find(|&d| glib::DateTime::from_utc(year, month, d, 0, 0, 0.0).is_ok())
            .unwrap_or(28);
        self.select(year, month, day.min(last_day));
    }

    fn refresh(&self) {
        let selected = self.selected.get();
        let (year, month, _) = selected;
        let Ok(first) = glib::DateTime::from_utc(year, month, 1, 0, 0, 0.0) else {
            return;
        };
        if let Ok(name) = first.format("%B") {
            self.month_label.set_text(&name);
        }
        self.year_label.set_text(&year.to_string());

        let start = i32::from(datetime_config::first_day());
        const NAMES: [&str; 7] = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"];
        for (column, label) in self.weekdays.iter().enumerate() {
            label.set_text(NAMES[(start as usize + column) % 7]);
        }
        // glib: Monday = 1 ... Sunday = 7.
        let lead = (first.day_of_week() - start).rem_euclid(7);
        let mut cells = self.cells.borrow_mut();
        cells.clear();
        for (index, button) in self.days.iter().enumerate() {
            let Ok(date) = first.add_days(index as i32 - lead) else {
                continue;
            };
            let cell = (date.year(), date.month(), date.day_of_month());
            cells.push(cell);
            button.set_label(&cell.2.to_string());

            let context = button.style_context();
            for class in ["suggested-action", "flat", "dim-label"] {
                context.remove_class(class);
            }
            if cell == selected {
                context.add_class("suggested-action");
            } else {
                context.add_class("flat");
                if cell.1 != month {
                    context.add_class("dim-label");
                }
            }
        }
    }
}

fn dim_label_centered(text: &str) -> gtk::Label {
    let label = gtk::Label::new(Some(text));
    label.style_context().add_class("dim-label");
    label
}

struct RegionGroup {
    card: gtk::Frame,
    expander: gtk::Expander,
    list: gtk::ListBox,
    entries: Vec<TimeZoneEntry>,
    haystacks: Vec<(String, String)>,
    populated: Cell<bool>,
}

impl RegionGroup {
    fn ensure_populated(&self, current_tz: &str, on_select: &Rc<dyn Fn(String)>) {
        if self.populated.get() {
            return;
        }
        for entry in &self.entries {
            let row = gtk::ListBoxRow::new();
            row.set_widget_name(&entry.id);
            row.set_activatable(true);

            let hbox = gtk::Box::new(gtk::Orientation::Horizontal, 12);
            hbox.set_border_width(10);

            let left = gtk::Box::new(gtk::Orientation::Vertical, 2);
            let name = gtk::Label::new(Some(&entry.city));
            name.set_xalign(0.0);
            let sub = gtk::Label::new(Some(&entry.id));
            sub.set_xalign(0.0);
            sub.style_context().add_class("dim-label");
            left.pack_start(&name, false, false, 0);
            left.pack_start(&sub, false, false, 0);

            let right = gtk::Box::new(gtk::Orientation::Horizontal, 10);
            right.set_valign(gtk::Align::Center);
            let offset = gtk::Label::new(Some(&entry.offset_label));
            offset.style_context().add_class("dim-label");
            right.pack_start(&offset, false, false, 0);

            // Radio-style indicator. The hidden partner lets it be cleared, and
            // the event box sends clicks to the row instead of the button.
            let none = gtk::RadioButton::new();
            none.set_no_show_all(true);
            let radio = gtk::RadioButton::from_widget(&none);
            radio.set_can_focus(false);
            radio.set_active(entry.id == current_tz);
            right.pack_start(&none, false, false, 0);
            let check = gtk::EventBox::new();
            check.set_above_child(true);
            check.set_visible_window(false);
            check.set_widget_name("tz-check");
            check.add(&radio);
            right.pack_start(&check, false, false, 0);

            hbox.pack_start(&left, true, true, 0);
            hbox.pack_end(&right, false, false, 0);
            row.add(&hbox);
            self.list.add(&row);
        }

        let on_select = on_select.clone();
        self.list.connect_row_activated(move |_, row| {
            on_select(row.widget_name().to_string());
        });

        self.list.show_all();
        self.refresh_selection(current_tz);
        self.populated.set(true);
    }

    fn refresh_selection(&self, current_tz: &str) {
        for child in self.list.children() {
            let Ok(row) = child.downcast::<gtk::ListBoxRow>() else {
                continue;
            };
            let is_current = row.widget_name().as_str() == current_tz;
            let Some(hbox) = row.child().and_then(|w| w.downcast::<gtk::Box>().ok()) else {
                continue;
            };
            for right in hbox.children().into_iter().filter_map(|w| w.downcast::<gtk::Box>().ok()) {
                let children = right.children();
                let none = children.iter().find_map(|w| w.clone().downcast::<gtk::RadioButton>().ok());
                let radio = children
                    .iter()
                    .find(|w| w.widget_name() == "tz-check")
                    .and_then(|w| w.clone().downcast::<gtk::EventBox>().ok())
                    .and_then(|e| e.child())
                    .and_then(|w| w.downcast::<gtk::RadioButton>().ok());
                if let (Some(none), Some(radio)) = (none, radio) {
                    if is_current {
                        radio.set_active(true);
                    } else {
                        none.set_active(true);
                    }
                }
            }
        }
    }
}

fn build_timezone_regions(
    container: &gtk::Box,
    groups_store: &Rc<RefCell<Vec<RegionGroup>>>,
    entries: Vec<TimeZoneEntry>,
    search: &gtk::SearchEntry,
    state: &Rc<RefCell<DateTimeStatus>>,
    on_select: &Rc<dyn Fn(String)>,
) {
    // Group preserving the existing sorted order (region, then city).
    let mut ordered_groups: Vec<(String, Vec<TimeZoneEntry>)> = Vec::new();
    for entry in entries {
        let region = if entry.region.is_empty() {
            "Other".to_string()
        } else {
            entry.region.clone()
        };
        if let Some((last_region, list)) = ordered_groups.last_mut() {
            if last_region == &region {
                list.push(entry);
                continue;
            }
        }
        ordered_groups.push((region, vec![entry]));
    }

    let mut groups = Vec::with_capacity(ordered_groups.len());
    for (idx, (region, region_entries)) in ordered_groups.into_iter().enumerate() {
        let frame = card();
        let count = region_entries.len();
        let header_label = format!("<b>{}</b>  <span alpha='60%'>({})</span>",
            gtk::glib::markup_escape_text(&region),
            count
        );
        let label = gtk::Label::new(None);
        label.set_markup(&header_label);
        label.set_xalign(0.0);
        label.set_margin_start(4);

        let expander = gtk::Expander::new(None);
        expander.set_label_widget(Some(&label));
        expander.set_expanded(false);
        expander.style_context().add_class("tz-region");

        let list = gtk::ListBox::new();
        list.set_selection_mode(gtk::SelectionMode::None);
        list.style_context().add_class("card-list");

        let haystacks: Vec<(String, String)> = region_entries
            .iter()
            .map(|e| {
                (
                    e.id.clone(),
                    format!("{} {} {} {}", e.display_name(), e.id, e.region, e.offset_label)
                        .to_lowercase(),
                )
            })
            .collect();

        let filter_haystacks = haystacks.clone();
        let search_for_filter = search.clone();
        list.set_filter_func(Some(Box::new(move |row| {
            let query = search_for_filter.text().trim().to_lowercase();
            if query.is_empty() {
                return true;
            }
            let id = row.widget_name();
            filter_haystacks
                .iter()
                .find(|(item_id, _)| item_id.as_str() == id.as_str())
                .is_some_and(|(_, haystack)| haystack.contains(&query))
        })));

        expander.add(&list);
        frame.add(&expander);
        container.pack_start(&frame, false, false, 0);

        // Lazily populate city rows only when this region is first expanded
        let groups_for_expand = groups_store.clone();
        let state_for_expand = state.clone();
        let on_select_for_expand = on_select.clone();
        expander.connect_expanded_notify(move |exp| {
            if !exp.is_expanded() {
                return;
            }
            let current_tz = state_for_expand.borrow().timezone.clone();
            if let Some(group) = groups_for_expand.borrow().get(idx) {
                group.ensure_populated(&current_tz, &on_select_for_expand);
            }
        });

        groups.push(RegionGroup {
            card: frame,
            expander,
            list,
            entries: region_entries,
            haystacks,
            populated: Cell::new(false),
        });
    }

    *groups_store.borrow_mut() = groups;
    container.show_all();
}

fn card() -> gtk::Frame {
    let frame = gtk::Frame::new(None);
    frame.set_shadow_type(gtk::ShadowType::None);
    frame.style_context().add_class("appearance-card");
    frame
}

fn section_heading(parent: &gtk::Box, title: &str) {
    let label = gtk::Label::new(None);
    label.set_markup(&format!("<b>{}</b>", gtk::glib::markup_escape_text(title)));
    label.set_xalign(0.0);
    label.set_margin_top(18);
    label.set_margin_bottom(6);
    parent.pack_start(&label, false, false, 0);
}

fn setting_row<W: IsA<gtk::Widget>>(title: &str, description: Option<&str>, control: &W) -> gtk::Box {
    let row = gtk::Box::new(gtk::Orientation::Horizontal, 16);
    row.set_margin_start(14);
    row.set_margin_end(14);
    row.set_margin_top(12);
    row.set_margin_bottom(12);

    let text = gtk::Box::new(gtk::Orientation::Vertical, 2);
    text.set_valign(gtk::Align::Center);
    let title_label = gtk::Label::new(Some(title));
    title_label.set_xalign(0.0);
    title_label.style_context().add_class("row-title");
    text.pack_start(&title_label, false, false, 0);

    if let Some(desc) = description {
        let desc_label = dim_label(desc);
        desc_label.style_context().add_class("muted");
        text.pack_start(&desc_label, false, false, 0);
    }

    row.pack_start(&text, true, true, 0);
    row.pack_end(control, false, false, 0);
    row
}

fn status_label() -> gtk::Label {
    let label = gtk::Label::new(None);
    label.set_xalign(0.0);
    label.set_line_wrap(true);
    label.set_margin_top(4);
    label.set_no_show_all(true);
    label
}

enum StatusKind {
    Ok,
    Warning,
    Error,
}

fn set_status(label: &gtk::Label, text: &str, kind: StatusKind) {
    let ctx = label.style_context();
    ctx.remove_class("user-status-ok");
    ctx.remove_class("user-status-warning");
    ctx.remove_class("user-status-error");
    let class = match kind {
        StatusKind::Ok => "user-status-ok",
        StatusKind::Warning => "user-status-warning",
        StatusKind::Error => "user-status-error",
    };
    ctx.add_class(class);
    label.set_text(text);
    label.show();
}

fn clear_status(label: &gtk::Label) {
    label.set_text("");
    label.hide();
}
