use crate::pages::user_config::{self, UserInfo};
use crate::widgets::{info_row, PageHeader};
use gtk::gdk::prelude::GdkContextExt;
use gtk::gdk_pixbuf::Pixbuf;
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::f64::consts::PI;
use std::path::PathBuf;
use std::rc::Rc;

const AVATAR_DISPLAY_SIZE: i32 = 112;

pub fn build(body: &gtk::Box, page_header: PageHeader) {
    let user_state = Rc::new(RefCell::new(match user_config::current_user() {
        Ok(info) => info,
        Err(err) => {
            show_fatal_error(body, &err);
            return;
        }
    }));

    let avatar_pixbuf: Rc<RefCell<Option<Pixbuf>>> = Rc::new(RefCell::new(
        user_state
            .borrow()
            .avatar_path
            .as_deref()
            .and_then(|p| user_config::prepare_avatar_pixbuf(p, AVATAR_DISPLAY_SIZE * 2).ok()),
    ));
    let dirty = Rc::new(Cell::new(false));
    let busy = Rc::new(Cell::new(false));
    let syncing_fields = Rc::new(Cell::new(false));

    // Register unsaved-changes guard with the page header so navigating away prompts first.
    {
        let dirty = dirty.clone();
        page_header.set_unsaved_guard("user", Rc::new(move || dirty.get()));
    }

    // --- Section A: Profile Picture Hero Card ---
    let hero_frame = card();
    hero_frame.set_margin_top(6);

    let hero = gtk::Box::new(gtk::Orientation::Horizontal, 24);
    hero.set_margin_top(24);
    hero.set_margin_bottom(24);
    hero.set_margin_start(28);
    hero.set_margin_end(28);
    hero.set_valign(gtk::Align::Center);

    let avatar_area = gtk::DrawingArea::new();
    avatar_area.set_size_request(AVATAR_DISPLAY_SIZE, AVATAR_DISPLAY_SIZE);
    avatar_area.set_halign(gtk::Align::Center);
    avatar_area.set_valign(gtk::Align::Center);
    {
        let avatar_pixbuf = avatar_pixbuf.clone();
        let user_state = user_state.clone();
        avatar_area.connect_draw(move |area, ctx| {
            let info = user_state.borrow();
            draw_circular_avatar(
                area,
                ctx,
                avatar_pixbuf.borrow().as_ref(),
                info.display_name(),
                &info.username,
            );
            gtk::glib::Propagation::Proceed
        });
    }

    let avatar_button = gtk::Button::new();
    avatar_button.set_relief(gtk::ReliefStyle::None);
    avatar_button.style_context().add_class("user-avatar-button");
    avatar_button.set_tooltip_text(Some("Change profile picture"));
    avatar_button.set_halign(gtk::Align::Center);
    avatar_button.set_valign(gtk::Align::Center);
    avatar_button.add(&avatar_area);
    hero.pack_start(&avatar_button, false, false, 0);

    let hero_info = gtk::Box::new(gtk::Orientation::Vertical, 6);
    hero_info.set_valign(gtk::Align::Center);

    let hero_name = gtk::Label::new(Some(user_state.borrow().display_name()));
    hero_name.set_xalign(0.0);
    hero_name.style_context().add_class("user-display-name");
    hero_info.pack_start(&hero_name, false, false, 0);

    let hero_handle = gtk::Label::new(Some(&format!("@{}", user_state.borrow().username)));
    hero_handle.set_xalign(0.0);
    hero_handle.style_context().add_class("dim-label");
    hero_info.pack_start(&hero_handle, false, false, 0);

    let avatar_actions = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    avatar_actions.set_margin_top(6);
    let change_pic_btn = gtk::Button::with_label("Change Picture…");
    let reset_pic_btn = gtk::Button::with_label("Reset to Default");
    reset_pic_btn.set_sensitive(user_state.borrow().avatar_path.is_some());
    avatar_actions.pack_start(&change_pic_btn, false, false, 0);
    avatar_actions.pack_start(&reset_pic_btn, false, false, 0);
    hero_info.pack_start(&avatar_actions, false, false, 0);

    let avatar_status = gtk::Label::new(None);
    avatar_status.set_xalign(0.0);
    avatar_status.set_line_wrap(true);
    avatar_status.set_no_show_all(true);
    hero_info.pack_start(&avatar_status, false, false, 0);

    hero.pack_start(&hero_info, true, true, 0);
    hero_frame.add(&hero);
    body.pack_start(&hero_frame, false, false, 0);

    // Popover shown when clicking the circular avatar directly.
    let popover = gtk::Popover::new(Some(&avatar_button));
    let popover_box = gtk::Box::new(gtk::Orientation::Vertical, 2);
    popover_box.set_margin_top(6);
    popover_box.set_margin_bottom(6);
    popover_box.set_margin_start(6);
    popover_box.set_margin_end(6);
    let pop_choose = gtk::ModelButton::new();
    pop_choose.set_label("Choose a Picture…");
    let pop_reset = gtk::ModelButton::new();
    pop_reset.set_label("Reset to Default");
    pop_reset.set_sensitive(user_state.borrow().avatar_path.is_some());
    popover_box.pack_start(&pop_choose, false, false, 0);
    popover_box.pack_start(&pop_reset, false, false, 0);
    popover_box.show_all();
    popover.add(&popover_box);

    {
        let popover = popover.clone();
        avatar_button.connect_clicked(move |_| {
            popover.popup();
        });
    }

    // --- Section B: Personal Information ---
    section_heading(body, "Personal Information");

    let first_entry = gtk::Entry::new();
    first_entry.set_text(&user_state.borrow().first_name);
    first_entry.set_placeholder_text(Some("First name"));

    let last_entry = gtk::Entry::new();
    last_entry.set_text(&user_state.borrow().last_name);
    last_entry.set_placeholder_text(Some("Last name"));

    let display_entry = gtk::Entry::new();
    display_entry.set_text(&user_state.borrow().real_name);
    display_entry.set_placeholder_text(Some("Full name / display name"));

    let cancel_btn = gtk::Button::with_label("Cancel");
    cancel_btn.set_sensitive(false);
    let save_btn = gtk::Button::with_label("Save");
    save_btn.style_context().add_class("suggested-action");
    save_btn.set_sensitive(false);
    let spinner = gtk::Spinner::new();
    spinner.set_no_show_all(true);

    let action_box = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    action_box.set_halign(gtk::Align::End);
    action_box.pack_start(&spinner, false, false, 0);
    action_box.pack_start(&cancel_btn, false, false, 0);
    action_box.pack_start(&save_btn, false, false, 0);

    let form_frame = card();
    let form_box = gtk::Box::new(gtk::Orientation::Vertical, 0);
    form_box.set_margin_start(4);
    form_box.set_margin_end(4);
    form_box.set_margin_top(4);
    form_box.set_margin_bottom(4);

    form_box.pack_start(&entry_row_box("First Name", &first_entry), false, false, 0);
    form_box.pack_start(&gtk::Separator::new(gtk::Orientation::Horizontal), false, false, 0);
    form_box.pack_start(&entry_row_box("Last Name", &last_entry), false, false, 0);
    form_box.pack_start(&gtk::Separator::new(gtk::Orientation::Horizontal), false, false, 0);
    form_box.pack_start(&entry_row_box("Display Name", &display_entry), false, false, 0);
    form_box.pack_start(&gtk::Separator::new(gtk::Orientation::Horizontal), false, false, 0);

    let action_inner = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    action_inner.set_margin_start(14);
    action_inner.set_margin_end(14);
    action_inner.set_margin_top(10);
    action_inner.set_margin_bottom(10);
    action_inner.pack_end(&action_box, false, false, 0);
    form_box.pack_start(&action_inner, false, false, 0);

    form_frame.add(&form_box);
    body.pack_start(&form_frame, false, false, 0);

    let info_status = gtk::Label::new(None);
    info_status.set_xalign(0.0);
    info_status.set_line_wrap(true);
    info_status.set_margin_top(4);
    info_status.set_no_show_all(true);
    body.pack_start(&info_status, false, false, 0);

    // --- Section C: Account Information (Read-only) ---
    section_heading(body, "Account Information");
    let account_card_container = gtk::Box::new(gtk::Orientation::Vertical, 0);
    rebuild_account_card(&account_card_container, &user_state.borrow());
    body.pack_start(&account_card_container, false, false, 0);

    if !user_state.borrow().accounts_service_available {
        let note = crate::widgets::dim_label(
            "AccountsService is not available in this session. Avatar uses ~/.face and profile updates use chfn.",
        );
        note.set_margin_top(8);
        body.pack_start(&note, false, false, 0);
    }

    // --- Helpers for dirty tracking ---
    let update_dirty: Rc<dyn Fn()> = {
        let user_state = user_state.clone();
        let display_entry = display_entry.clone();
        let dirty = dirty.clone();
        let busy = busy.clone();
        let save_btn = save_btn.clone();
        let cancel_btn = cancel_btn.clone();
        Rc::new(move || {
            let current = display_entry.text().trim().to_string();
            let original = user_state.borrow().real_name.trim().to_string();
            let is_dirty = current != original;
            dirty.set(is_dirty);
            save_btn.set_sensitive(is_dirty && !busy.get());
            cancel_btn.set_sensitive(is_dirty && !busy.get());
        })
    };

    // Sync Display Name when First or Last Name changes
    {
        let first_for_signal = first_entry.clone();
        let last_for_signal = last_entry.clone();
        let first_entry = first_entry.clone();
        let last_entry = last_entry.clone();
        let display_entry = display_entry.clone();
        let syncing = syncing_fields.clone();
        let update_dirty = update_dirty.clone();
        let sync_display = move || {
            if syncing.get() {
                return;
            }
            syncing.set(true);
            let f = first_entry.text().trim().to_string();
            let l = last_entry.text().trim().to_string();
            let combined = match (f.is_empty(), l.is_empty()) {
                (true, true) => String::new(),
                (false, true) => f,
                (true, false) => l,
                (false, false) => format!("{f} {l}"),
            };
            display_entry.set_text(&combined);
            syncing.set(false);
            update_dirty();
        };
        let sync_display_1 = sync_display.clone();
        first_for_signal.connect_changed(move |_| sync_display_1());
        last_for_signal.connect_changed(move |_| sync_display());
    }

    {
        let update_dirty = update_dirty.clone();
        let syncing = syncing_fields.clone();
        display_entry.connect_changed(move |_| {
            if !syncing.get() {
                update_dirty();
            }
        });
    }

    // Cancel reverts entries to saved UserInfo
    {
        let user_state = user_state.clone();
        let first_entry = first_entry.clone();
        let last_entry = last_entry.clone();
        let display_entry = display_entry.clone();
        let syncing = syncing_fields.clone();
        let info_status = info_status.clone();
        let update_dirty = update_dirty.clone();
        cancel_btn.connect_clicked(move |_| {
            let info = user_state.borrow();
            syncing.set(true);
            first_entry.set_text(&info.first_name);
            last_entry.set_text(&info.last_name);
            display_entry.set_text(&info.real_name);
            syncing.set(false);
            clear_status(&info_status);
            update_dirty();
        });
    }

    // Save updates real name asynchronously
    {
        let user_state = user_state.clone();
        let first_entry = first_entry.clone();
        let last_entry = last_entry.clone();
        let display_entry = display_entry.clone();
        let hero_name = hero_name.clone();
        let avatar_area = avatar_area.clone();
        let account_card_container = account_card_container.clone();
        let info_status = info_status.clone();
        let save_btn = save_btn.clone();
        let cancel_btn = cancel_btn.clone();
        let spinner = spinner.clone();
        let busy = busy.clone();
        let syncing = syncing_fields.clone();
        let update_dirty = update_dirty.clone();
        save_btn.clone().connect_clicked(move |_| {
            if busy.get() {
                return;
            }
            let new_name = display_entry.text().trim().to_string();
            if let Err(err) = user_config::validate_full_name(&new_name) {
                set_status(&info_status, &err, StatusKind::Error);
                return;
            }
            busy.set(true);
            save_btn.set_sensitive(false);
            cancel_btn.set_sensitive(false);
            spinner.show();
            spinner.start();
            clear_status(&info_status);

            let info_snapshot = user_state.borrow().clone();
            let user_state = user_state.clone();
            let first_entry = first_entry.clone();
            let last_entry = last_entry.clone();
            let display_entry = display_entry.clone();
            let hero_name = hero_name.clone();
            let avatar_area = avatar_area.clone();
            let account_card_container = account_card_container.clone();
            let info_status = info_status.clone();
            let spinner = spinner.clone();
            let busy = busy.clone();
            let syncing = syncing.clone();
            let update_dirty = update_dirty.clone();
            crate::widgets::spawn_async(
                move || user_config::update_real_name(&info_snapshot, &new_name),
                move |result| {
                    spinner.stop();
                    spinner.hide();
                    busy.set(false);
                    match result {
                        Ok(res) => {
                            let new_real = display_entry.text().trim().to_string();
                            let (first, last) = user_config::split_full_name(&new_real);
                            {
                                let mut info = user_state.borrow_mut();
                                info.real_name = new_real;
                                info.first_name = first;
                                info.last_name = last;
                            }
                            let info = user_state.borrow();
                            syncing.set(true);
                            first_entry.set_text(&info.first_name);
                            last_entry.set_text(&info.last_name);
                            display_entry.set_text(&info.real_name);
                            syncing.set(false);
                            hero_name.set_text(info.display_name());
                            avatar_area.queue_draw();
                            rebuild_account_card(&account_card_container, &info);
                            if res.warnings.is_empty() {
                                set_status(&info_status, &res.message, StatusKind::Ok);
                            } else {
                                set_status(
                                    &info_status,
                                    &format!("{} ({})", res.message, res.warnings.join(" ")),
                                    StatusKind::Warning,
                                );
                            }
                        }
                        Err(err) => {
                            set_status(&info_status, &err, StatusKind::Error);
                        }
                    }
                    update_dirty();
                },
            );
        });
    }

    // --- Choose Picture handler ---
    let choose_picture: Rc<dyn Fn()> = {
        let body = body.clone();
        let user_state = user_state.clone();
        let avatar_pixbuf = avatar_pixbuf.clone();
        let avatar_area = avatar_area.clone();
        let reset_pic_btn = reset_pic_btn.clone();
        let pop_reset = pop_reset.clone();
        let avatar_status = avatar_status.clone();
        let popover = popover.clone();
        Rc::new(move || {
            popover.popdown();
            let Some(path) = open_avatar_chooser(&body) else {
                return;
            };
            let info_snapshot = user_state.borrow().clone();
            let user_state = user_state.clone();
            let avatar_pixbuf = avatar_pixbuf.clone();
            let avatar_area = avatar_area.clone();
            let reset_pic_btn = reset_pic_btn.clone();
            let pop_reset = pop_reset.clone();
            let avatar_status = avatar_status.clone();
            crate::widgets::spawn_async(
                move || user_config::apply_avatar(&path, &info_snapshot),
                move |result| match result {
                    Ok(updated) => {
                        let pixbuf = updated.path.as_deref().and_then(|p| {
                            user_config::prepare_avatar_pixbuf(p, AVATAR_DISPLAY_SIZE * 2).ok()
                        });
                        user_state.borrow_mut().avatar_path = updated.path.clone();
                        *avatar_pixbuf.borrow_mut() = pixbuf;
                        avatar_area.queue_draw();
                        let has_avatar = updated.path.is_some();
                        reset_pic_btn.set_sensitive(has_avatar);
                        pop_reset.set_sensitive(has_avatar);
                        if updated.warnings.is_empty() {
                            set_status(&avatar_status, "Profile picture updated.", StatusKind::Ok);
                        } else {
                            set_status(
                                &avatar_status,
                                &updated.warnings.join(" "),
                                StatusKind::Warning,
                            );
                        }
                    }
                    Err(err) => {
                        set_status(&avatar_status, &err, StatusKind::Error);
                    }
                },
            );
        })
    };

    // --- Reset Picture handler ---
    let reset_picture: Rc<dyn Fn()> = {
        let body = body.clone();
        let user_state = user_state.clone();
        let avatar_pixbuf = avatar_pixbuf.clone();
        let avatar_area = avatar_area.clone();
        let reset_pic_btn = reset_pic_btn.clone();
        let pop_reset = pop_reset.clone();
        let avatar_status = avatar_status.clone();
        let popover = popover.clone();
        Rc::new(move || {
            popover.popdown();
            let parent = body
                .toplevel()
                .and_then(|w| w.downcast::<gtk::Window>().ok());
            let dialog = gtk::MessageDialog::new(
                parent.as_ref(),
                gtk::DialogFlags::MODAL | gtk::DialogFlags::DESTROY_WITH_PARENT,
                gtk::MessageType::Question,
                gtk::ButtonsType::None,
                "Reset profile picture to default?",
            );
            dialog.set_secondary_text(Some(
                "Your custom profile picture will be removed and replaced with your initials.",
            ));
            dialog.add_button("Cancel", gtk::ResponseType::Cancel);
            let remove_btn = dialog.add_button("Reset", gtk::ResponseType::Accept);
            remove_btn.style_context().add_class("destructive-action");
            let response = dialog.run();
            dialog.close();
            if response != gtk::ResponseType::Accept {
                return;
            }

            let info_snapshot = user_state.borrow().clone();
            let user_state = user_state.clone();
            let avatar_pixbuf = avatar_pixbuf.clone();
            let avatar_area = avatar_area.clone();
            let reset_pic_btn = reset_pic_btn.clone();
            let pop_reset = pop_reset.clone();
            let avatar_status = avatar_status.clone();
            crate::widgets::spawn_async(
                move || user_config::reset_avatar(&info_snapshot),
                move |result| match result {
                    Ok(updated) => {
                        user_state.borrow_mut().avatar_path = None;
                        *avatar_pixbuf.borrow_mut() = None;
                        avatar_area.queue_draw();
                        reset_pic_btn.set_sensitive(false);
                        pop_reset.set_sensitive(false);
                        if updated.warnings.is_empty() {
                            set_status(
                                &avatar_status,
                                "Profile picture reset to default.",
                                StatusKind::Ok,
                            );
                        } else {
                            set_status(
                                &avatar_status,
                                &updated.warnings.join(" "),
                                StatusKind::Warning,
                            );
                        }
                    }
                    Err(err) => {
                        set_status(&avatar_status, &err, StatusKind::Error);
                    }
                },
            );
        })
    };

    {
        let choose = choose_picture.clone();
        change_pic_btn.connect_clicked(move |_| choose());
    }
    {
        let choose = choose_picture.clone();
        pop_choose.connect_clicked(move |_| choose());
    }
    {
        let reset = reset_picture.clone();
        reset_pic_btn.connect_clicked(move |_| reset());
    }
    {
        let reset = reset_picture.clone();
        pop_reset.connect_clicked(move |_| reset());
    }
}

fn open_avatar_chooser(body: &gtk::Box) -> Option<PathBuf> {
    let parent = body
        .toplevel()
        .and_then(|w| w.downcast::<gtk::Window>().ok());
    let dialog = gtk::FileChooserDialog::with_buttons(
        Some("Choose Profile Picture"),
        parent.as_ref(),
        gtk::FileChooserAction::Open,
        &[
            ("Cancel", gtk::ResponseType::Cancel),
            ("Apply", gtk::ResponseType::Accept),
        ],
    );
    let filter = gtk::FileFilter::new();
    filter.set_name(Some("Images"));
    filter.add_pixbuf_formats();
    dialog.add_filter(filter);

    // Live square center-cropped preview widget
    let preview_image = gtk::Image::new();
    preview_image.set_size_request(180, 180);
    preview_image.set_margin_start(12);
    preview_image.set_margin_end(12);
    preview_image.set_margin_top(12);
    preview_image.set_margin_bottom(12);
    dialog.set_preview_widget(&preview_image);
    dialog.set_use_preview_label(false);
    dialog.connect_update_preview(move |chooser| {
        let preview = chooser
            .preview_filename()
            .and_then(|path| user_config::prepare_avatar_pixbuf(&path, 160).ok());
        if let Some(pb) = preview {
            preview_image.set_from_pixbuf(Some(&pb));
            chooser.set_preview_widget_active(true);
        } else {
            preview_image.clear();
            chooser.set_preview_widget_active(false);
        }
    });

    let response = dialog.run();
    let selected = (response == gtk::ResponseType::Accept)
        .then(|| dialog.filename())
        .flatten();
    dialog.close();
    selected
}

fn draw_circular_avatar(
    area: &gtk::DrawingArea,
    ctx: &gtk::cairo::Context,
    pixbuf: Option<&Pixbuf>,
    display_name: &str,
    username: &str,
) {
    let w = area.allocated_width() as f64;
    let h = area.allocated_height() as f64;
    let size = w.min(h);
    let cx = w / 2.0;
    let cy = h / 2.0;
    let radius = (size / 2.0) - 2.0;
    if radius <= 0.0 {
        return;
    }

    let style = area.style_context();
    let accent = style
        .lookup_color("theme_selected_bg_color")
        .unwrap_or(gtk::gdk::RGBA::new(0.21, 0.52, 0.89, 1.0));
    let border = style
        .lookup_color("borders")
        .unwrap_or(gtk::gdk::RGBA::new(0.5, 0.5, 0.5, 0.35));

    let _ = ctx.save();
    ctx.arc(cx, cy, radius, 0.0, 2.0 * PI);
    ctx.clip();

    if let Some(img) = pixbuf {
        let iw = img.width() as f64;
        let ih = img.height() as f64;
        if iw > 0.0 && ih > 0.0 {
            let scale = (radius * 2.0 / iw).max(radius * 2.0 / ih);
            ctx.translate(cx - (iw * scale) / 2.0, cy - (ih * scale) / 2.0);
            ctx.scale(scale, scale);
            ctx.set_source_pixbuf(img, 0.0, 0.0);
            let _ = ctx.paint();
        }
    } else {
        // Fallback tinted circle + initials
        ctx.set_source_rgba(accent.red(), accent.green(), accent.blue(), 0.2);
        let _ = ctx.paint();

        let text = user_config::initials(display_name, username);
        ctx.select_font_face(
            "Sans",
            gtk::cairo::FontSlant::Normal,
            gtk::cairo::FontWeight::Bold,
        );
        ctx.set_font_size(radius * 0.72);
        if let Ok(extents) = ctx.text_extents(&text) {
            ctx.set_source_rgba(accent.red(), accent.green(), accent.blue(), 1.0);
            ctx.move_to(
                cx - extents.width() / 2.0 - extents.x_bearing(),
                cy - extents.height() / 2.0 - extents.y_bearing(),
            );
            let _ = ctx.show_text(&text);
        }
    }
    let _ = ctx.restore();

    // Subtle circular ring
    ctx.arc(cx, cy, radius, 0.0, 2.0 * PI);
    ctx.set_source_rgba(border.red(), border.green(), border.blue(), border.alpha().max(0.4));
    ctx.set_line_width(1.5);
    let _ = ctx.stroke();
}

fn rebuild_account_card(container: &gtk::Box, info: &UserInfo) {
    for child in container.children() {
        container.remove(&child);
    }
    let mut rows = vec![
        info_row("Display Name", info.display_name()),
        info_row("Username", &info.username),
        info_row("User ID (UID)", &info.uid.to_string()),
        info_row("Home Directory", &info.home_dir.to_string_lossy()),
    ];
    if let Some(ref account_type) = info.account_type {
        rows.push(info_row("Account Type", account_type));
    }
    add_card_rows(container, rows);
    container.show_all();
}

fn card() -> gtk::Frame {
    let frame = gtk::Frame::new(None);
    frame.set_shadow_type(gtk::ShadowType::None);
    frame.style_context().add_class("appearance-card");
    frame
}

fn add_card_rows(parent: &gtk::Box, rows: Vec<gtk::ListBoxRow>) {
    let frame = card();
    let list = gtk::ListBox::new();
    list.set_selection_mode(gtk::SelectionMode::None);
    list.set_margin_start(4);
    list.set_margin_end(4);
    list.set_margin_top(4);
    list.set_margin_bottom(4);
    list.set_header_func(Some(Box::new(|row, before| {
        if before.is_some() {
            row.set_header(Some(&gtk::Separator::new(gtk::Orientation::Horizontal)));
        }
    })));
    for row in rows {
        list.add(&row);
    }
    frame.add(&list);
    parent.pack_start(&frame, false, false, 0);
}

fn section_heading(parent: &gtk::Box, title: &str) {
    let label = gtk::Label::new(None);
    label.set_markup(&format!("<b>{}</b>", gtk::glib::markup_escape_text(title)));
    label.set_xalign(0.0);
    label.set_margin_top(18);
    label.set_margin_bottom(6);
    parent.pack_start(&label, false, false, 0);
}

fn entry_row_box(title: &str, entry: &gtk::Entry) -> gtk::Box {
    let hbox = gtk::Box::new(gtk::Orientation::Horizontal, 16);
    hbox.set_margin_start(14);
    hbox.set_margin_end(14);
    hbox.set_margin_top(10);
    hbox.set_margin_bottom(10);

    let label = gtk::Label::new(Some(title));
    label.set_xalign(0.0);
    label.set_size_request(140, -1);
    hbox.pack_start(&label, false, false, 0);

    entry.set_hexpand(true);
    hbox.pack_start(entry, true, true, 0);

    hbox
}

fn show_fatal_error(body: &gtk::Box, message: &str) {
    let frame = card();
    let label = gtk::Label::new(Some(&format!(
        "Could not load user account information: {message}"
    )));
    label.set_xalign(0.0);
    label.set_line_wrap(true);
    label.set_margin_start(18);
    label.set_margin_end(18);
    label.set_margin_top(18);
    label.set_margin_bottom(18);
    frame.add(&label);
    body.pack_start(&frame, false, false, 0);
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
