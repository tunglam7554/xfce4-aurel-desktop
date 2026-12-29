use crate::appearance_config::{self, AppearanceMode, Theme};
use crate::widgets::dim_label;
use gtk::gdk::prelude::GdkContextExt;
use gtk::prelude::*;
use std::cell::RefCell;
use std::ffi::{c_char, c_uint, CString};
use std::path::PathBuf;
use std::rc::Rc;

#[repr(C)]
struct XcursorImage {
    version: c_uint,
    size: c_uint,
    width: c_uint,
    height: c_uint,
    xhot: c_uint,
    yhot: c_uint,
    delay: c_uint,
    pixels: *mut c_uint,
}

#[link(name = "Xcursor")]
extern "C" {
    #[allow(non_snake_case)]
    fn XcursorLibraryLoadImage(
        name: *const c_char,
        theme: *const c_char,
        size: i32,
    ) -> *mut XcursorImage;
    fn XcursorImageDestroy(image: *mut XcursorImage);
}

pub fn build(body: &gtk::Box, page_header: crate::widgets::PageHeader) {
    let content_stack = gtk::Stack::new();
    content_stack.set_transition_type(gtk::StackTransitionType::SlideLeftRight);
    content_stack.set_transition_duration(180);
    // Each view takes only its own height, so a long theme grid does not
    // leave the main view with empty space to scroll through.
    content_stack.set_vhomogeneous(false);

    let main_page = gtk::Box::new(gtk::Orientation::Vertical, 6);
    let icon_theme_page = gtk::Box::new(gtk::Orientation::Vertical, 12);
    let cursor_theme_page = gtk::Box::new(gtk::Orientation::Vertical, 12);
    content_stack.add_named(&main_page, "main");
    content_stack.add_named(&icon_theme_page, "icon-themes");
    content_stack.add_named(&cursor_theme_page, "cursor-themes");
    body.pack_start(&content_stack, true, true, 0);

    section_heading(&main_page, "Style");
    let current_mode = appearance_config::current_mode();
    let wallpaper = appearance_config::current_wallpaper();
    // Decoding a large wallpaper is slow, so it is loaded in the background.
    let wallpaper_preview = wallpaper.as_ref().map(|_| Wallpaper::default());
    let effective_mode = match current_mode {
        AppearanceMode::System
            if appearance_config::current_gtk_theme()
                .is_some_and(|theme| theme.to_ascii_lowercase().contains("dark")) =>
        {
            AppearanceMode::Dark
        }
        AppearanceMode::System => AppearanceMode::Light,
        mode => mode,
    };
    let light_choice = style_choice(
        gtk::RadioButton::new(),
        "Default",
        wallpaper_preview.as_ref(),
        false,
    );
    let dark_choice = style_choice(
        gtk::RadioButton::from_widget(&light_choice),
        "Dark",
        wallpaper_preview.as_ref(),
        true,
    );
    let mode_frame = appearance_card();
    mode_frame.set_halign(gtk::Align::Fill);
    mode_frame.set_hexpand(true);
    mode_frame.style_context().add_class("style-selector");
    let previews = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    previews.set_homogeneous(true);
    previews.set_halign(gtk::Align::Center);
    previews.set_margin_start(18);
    previews.set_margin_end(18);
    previews.set_margin_top(14);
    previews.set_margin_bottom(14);
    previews.pack_start(&light_choice, true, true, 0);
    previews.pack_start(&dark_choice, true, true, 0);
    mode_frame.add(&previews);
    main_page.pack_start(&mode_frame, false, false, 0);
    if let (Some(path), Some(image)) = (&wallpaper, &wallpaper_preview) {
        load_wallpaper(path, image.clone());
    }
    match effective_mode {
        AppearanceMode::Dark => dark_choice.set_active(true),
        AppearanceMode::Light | AppearanceMode::System => light_choice.set_active(true),
    }
    let mode_status = status_label(&main_page);
    {
        let mode_status = mode_status.clone();
        let buttons = [light_choice.clone(), dark_choice.clone()];
        let previous = Rc::new(RefCell::new(effective_mode));
        for (mode, button) in [
            (AppearanceMode::Light, light_choice),
            (AppearanceMode::Dark, dark_choice),
        ] {
            let status = mode_status.clone();
            let buttons = buttons.clone();
            let previous = previous.clone();
            button.connect_toggled(move |button| {
                if !button.is_active() || *previous.borrow() == mode {
                    return;
                }
            match appearance_config::apply_mode(mode) {
                Ok(()) => {
                        *previous.borrow_mut() = mode;
                        status.set_text("");
                        status.hide();
                }
                Err(error) => {
                        status.set_text(&error);
                        status.show();
                        let previous_mode = *previous.borrow();
                        buttons[0].set_active(previous_mode != AppearanceMode::Dark);
                        buttons[1].set_active(previous_mode == AppearanceMode::Dark);
                    }
                }
            });
        }
    }

    section_heading(&main_page, "GTK Theme");
    let gtk_themes = appearance_config::gtk_themes();
    let gtk_combo = theme_combo(&gtk_themes, appearance_config::current_gtk_theme().as_deref());
    let gtk_row = setting_row("Theme", &gtk_combo);
    let gtk_empty = if gtk_themes.is_empty() {
        Some("No installed GTK3 themes were found in the standard theme directories.")
    } else {
        None
    };
    gtk_combo.set_sensitive(!gtk_themes.is_empty());
    add_appearance_card(&main_page, vec![gtk_row]);
    let gtk_status = status_label(&main_page);
    if let Some(message) = gtk_empty {
        gtk_status.set_text(message);
        gtk_status.show();
    } else if let Some(current) = appearance_config::current_gtk_theme() {
        if !gtk_themes.iter().any(|theme| theme.id == current) {
            gtk_status.set_text(&format!("The active GTK theme “{current}” is not available in the theme directories."));
            gtk_status.show();
        }
    } else {
        gtk_status.set_text("Could not detect the active GTK theme.");
        gtk_status.show();
    }
    {
        let status = gtk_status.clone();
        let previous = Rc::new(RefCell::new(gtk_combo.active_id().map(|id| id.to_string())));
        let previous_value = previous.clone();
        gtk_combo.connect_changed(move |combo| {
            let Some(id) = combo.active_id().map(|id| id.to_string()) else { return };
            if previous_value.borrow().as_deref() == Some(&id) { return; }
            match appearance_config::apply_gtk_theme(&id) {
                Ok(()) => {
                    *previous_value.borrow_mut() = Some(id);
                    status.set_text("");
                    status.hide();
                }
                Err(error) => {
                    status.set_text(&error);
                    status.show();
                    if let Some(previous) = previous_value.borrow().as_deref() {
                        combo.set_active_id(Some(previous));
                    }
                }
            }
        });
    }

    build_theme_section(
        &main_page,
        &icon_theme_page,
        &content_stack,
        &page_header,
        AppearanceThemeKind::Icon,
    );
    build_theme_section(
        &main_page,
        &cursor_theme_page,
        &content_stack,
        &page_header,
        AppearanceThemeKind::Cursor,
    );
    build_typography_section(&main_page);
}

fn build_typography_section(main_page: &gtk::Box) {
    section_heading(main_page, "Typography");

    let families = appearance_config::available_font_families();
    let current_font = appearance_config::current_interface_font();
    let current_family = current_font
        .as_ref()
        .map(|(family, _)| family.clone())
        .unwrap_or_else(|| "Sans".into());
    let current_size = current_font
        .as_ref()
        .map(|(_, size)| (size * 2.0).round() / 2.0)
        .unwrap_or(10.0);

    let font_button = gtk::FontButton::new();
    font_button.set_title("Select Interface Font");
    font_button.set_show_size(false);
    font_button.set_show_style(false);
    font_button.set_use_font(true);
    font_button.set_use_size(false);
    let mut font_description = gtk::pango::FontDescription::from_string("Sans 10");
    font_description.set_family(&current_family);
    font_description.set_size((current_size * gtk::pango::SCALE as f64).round() as i32);
    font_button.set_font_desc(&font_description);
    font_button.set_sensitive(!families.is_empty());

    let adjustment = gtk::Adjustment::new(current_size, 6.0, 72.0, 0.5, 2.0, 0.0);
    let size_spin = gtk::SpinButton::new(Some(&adjustment), 0.5, 1);
    crate::widgets::ignore_scroll(&size_spin);
    crate::widgets::prevent_spin_wheel_change(&size_spin);
    size_spin.set_numeric(true);
    size_spin.set_width_chars(6);
    let size_control = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    size_control.set_valign(gtk::Align::Center);
    size_control.pack_start(&size_spin, false, false, 0);
    size_control.pack_start(&gtk::Label::new(Some("pt")), false, false, 0);
    size_spin.set_sensitive(!families.is_empty());

    add_appearance_card(
        main_page,
        vec![
            setting_row_widget("Interface Font", &font_button),
            setting_row_widget("Default Font Size", &size_control),
        ],
    );

    let status = status_label(main_page);
    if families.is_empty() {
        status.set_text("No installed font families could be detected.");
        status.show();
        return;
    }
    if !families
        .iter()
        .any(|family| family.eq_ignore_ascii_case(&current_family))
        && !["Sans", "Serif", "Monospace"]
            .iter()
            .any(|family| family.eq_ignore_ascii_case(&current_family))
    {
        status.set_text(&format!(
            "The active font family “{current_family}” is not currently installed. Choose an installed font to replace it."
        ));
        status.show();
    }

    let active_family = Rc::new(RefCell::new(current_family));
    let active_size = Rc::new(RefCell::new(current_size));

    {
        let status = status.clone();
        let size_spin = size_spin.clone();
        let active_family = active_family.clone();
        let active_size = active_size.clone();
        font_button.connect_font_set(move |button| {
            let Some(description) = button.font_desc() else {
                return;
            };
            let Some(family) = description.family().map(|family| family.to_string()) else {
                return;
            };
            if active_family.borrow().eq_ignore_ascii_case(&family) {
                return;
            }

            let size = size_spin.value();
            match appearance_config::apply_interface_font(&family, size) {
                Ok(()) => {
                    *active_family.borrow_mut() = family;
                    *active_size.borrow_mut() = size;
                    status.set_text("");
                    status.hide();
                }
                Err(error) => {
                    status.set_text(&error);
                    status.show();
                    let mut previous = gtk::pango::FontDescription::from_string("Sans 10");
                    previous.set_family(&active_family.borrow());
                    previous.set_size(
                        (*active_size.borrow() * gtk::pango::SCALE as f64).round() as i32,
                    );
                    button.set_font_desc(&previous);
                }
            }
        });
    }

    {
        let status = status.clone();
        let font_button = font_button.clone();
        let active_family = active_family.clone();
        let active_size = active_size.clone();
        size_spin.connect_value_changed(move |spin| {
            let size = spin.value();
            if (size - *active_size.borrow()).abs() < 0.01 {
                return;
            }
            let family = active_family.borrow().clone();
            match appearance_config::apply_interface_font(&family, size) {
                Ok(()) => {
                    *active_size.borrow_mut() = size;
                    status.set_text("");
                    status.hide();
                    let mut description = gtk::pango::FontDescription::from_string("Sans 10");
                    description.set_family(&family);
                    description.set_size((size * gtk::pango::SCALE as f64).round() as i32);
                    font_button.set_font_desc(&description);
                }
                Err(error) => {
                    status.set_text(&error);
                    status.show();
                    spin.set_value(*active_size.borrow());
                }
            }
        });
    }
}

#[derive(Clone, Copy)]
enum AppearanceThemeKind {
    Icon,
    Cursor,
}

impl AppearanceThemeKind {
    fn themes(self) -> Vec<Theme> {
        match self {
            Self::Icon => appearance_config::icon_themes(),
            Self::Cursor => appearance_config::cursor_themes(),
        }
    }

    fn current(self) -> Option<String> {
        match self {
            Self::Icon => appearance_config::current_icon_theme(),
            Self::Cursor => appearance_config::current_cursor_theme(),
        }
    }

    fn apply(self, id: &str) -> Result<(), String> {
        match self {
            Self::Icon => appearance_config::apply_icon_theme(id),
            Self::Cursor => appearance_config::apply_cursor_theme(id),
        }
    }

    fn section_title(self) -> &'static str {
        match self {
            Self::Icon => "Icon Theme",
            Self::Cursor => "Cursor Theme",
        }
    }

    fn subpage_title(self) -> &'static str {
        match self {
            Self::Icon => "Icon Themes",
            Self::Cursor => "Cursor Themes",
        }
    }

    fn stack_name(self) -> &'static str {
        match self {
            Self::Icon => "icon-themes",
            Self::Cursor => "cursor-themes",
        }
    }

    fn singular_name(self) -> &'static str {
        match self {
            Self::Icon => "icon theme",
            Self::Cursor => "cursor theme",
        }
    }

    fn plural_name(self) -> &'static str {
        match self {
            Self::Icon => "icon themes",
            Self::Cursor => "cursor themes",
        }
    }
}

fn build_theme_section(
    main_page: &gtk::Box,
    theme_page: &gtk::Box,
    page_stack: &gtk::Stack,
    page_header: &crate::widgets::PageHeader,
    kind: AppearanceThemeKind,
) {
    section_heading(main_page, kind.section_title());
    let themes = Rc::new(kind.themes());
    let current_id = kind.current();
    let current_theme = current_id
        .as_deref()
        .and_then(|id| themes.iter().find(|theme| theme.id == id));
    let recent_ids = Rc::new(RefCell::new(initial_recent_themes(
        &themes,
        current_id.as_deref(),
        kind,
    )));
    let active_id = Rc::new(RefCell::new(current_id.clone()));

    let mut featured_cards = Vec::new();
    for _ in 0..3 {
        featured_cards.push(theme_card("", None, false, kind));
    }
    let featured_cards = Rc::new(featured_cards);
    let view_more_card = view_more_card();
    let main_cards = gtk::Box::new(gtk::Orientation::Horizontal, 10);
    main_cards.set_margin_top(4);
    main_cards.set_valign(gtk::Align::Start);
    main_cards.set_vexpand(false);
    for card in featured_cards.iter() {
        main_cards.pack_start(&card.button, false, false, 0);
    }
    main_cards.pack_start(&view_more_card, false, false, 0);
    main_page.pack_start(&main_cards, false, false, 0);

    let main_status = status_label(main_page);
    if themes.is_empty() {
        main_status.set_text(&format!("No installed {} were found.", kind.plural_name()));
        main_status.show();
    } else if let Some(id) = current_id.as_deref() {
        if current_theme.is_none() {
            main_status.set_text(&format!(
                "The active {} “{id}” is not available in the theme directories.",
                kind.singular_name()
            ));
            main_status.show();
        }
    } else {
        main_status.set_text(&format!("Could not detect the active {}.", kind.singular_name()));
        main_status.show();
    }

    let grid = gtk::FlowBox::new();
    grid.set_selection_mode(gtk::SelectionMode::None);
    grid.set_homogeneous(true);
    grid.set_min_children_per_line(2);
    grid.set_max_children_per_line(4);
    grid.set_row_spacing(12);
    grid.set_column_spacing(12);
    grid.set_valign(gtk::Align::Start);
    grid.set_hexpand(true);
    let grid_status = status_label(theme_page);
    if themes.is_empty() {
        grid_status.set_text(&format!("No installed {} were found.", kind.plural_name()));
        grid_status.show();
    }

    theme_page.pack_start(&grid, false, false, 0);

    let grid_cards = Rc::new(RefCell::new(Vec::new()));
    refresh_recent_cards(&featured_cards, &themes, &recent_ids, &active_id, kind);
    let selection = ThemeSelection {
        themes: themes.clone(),
        grid_cards: grid_cards.clone(),
        featured_cards: featured_cards.clone(),
        active_id: active_id.clone(),
        recent_ids: recent_ids.clone(),
        main_status: main_status.clone(),
        grid_status: grid_status.clone(),
        kind,
    };

    for card in featured_cards.iter() {
        let selection = selection.clone();
        let id = card.theme_id.clone();
        card.button.connect_clicked(move |_| {
            let Some(id) = id.borrow().clone() else { return };
            let Some(theme) = selection.themes.iter().find(|theme| theme.id == id) else {
                return;
            };
            select_appearance_theme(theme, &selection);
        });
    }

    // The full grid can hold many themes, so it is only built when first opened.
    let stack = page_stack.clone();
    let header = page_header.clone();
    let subpage = kind.subpage_title().to_owned();
    let stack_name = kind.stack_name().to_owned();
    view_more_card.connect_clicked(move |_| {
        if selection.grid_cards.borrow().is_empty() {
            build_theme_grid(&grid, &selection);
        }
        let scroll = stack
            .ancestor(gtk::ScrolledWindow::static_type())
            .and_then(|widget| widget.downcast::<gtk::ScrolledWindow>().ok())
            .map(|scrolled| scrolled.vadjustment());
        let main_position = scroll.as_ref().map_or(0.0, |scroll| scroll.value());
        let back_stack = stack.clone();
        let back_scroll = scroll.clone();
        header.show_subpage(
            &subpage,
            Rc::new(move || {
                back_stack.set_visible_child_name("main");
                // Restore the position once the main view has its height again.
                if let Some(scroll) = back_scroll.clone() {
                    gtk::glib::timeout_add_local_once(
                        std::time::Duration::from_millis(220),
                        move || scroll.set_value(main_position),
                    );
                }
            }),
        );
        stack.set_visible_child_name(&stack_name);
        // A newly opened list starts at the top.
        if let Some(scroll) = scroll {
            scroll.set_value(scroll.lower());
        }
    });
}

fn build_theme_grid(grid: &gtk::FlowBox, selection: &ThemeSelection) {
    for theme in selection.themes.iter() {
        let selected = selection.active_id.borrow().as_deref() == Some(theme.id.as_str());
        let card = theme_card(&theme.name, Some(&theme.id), selected, selection.kind);
        let id = theme.id.clone();
        let on_click = selection.clone();
        card.button.connect_clicked(move |_| {
            let Some(theme) = on_click.themes.iter().find(|theme| theme.id == id) else {
                return;
            };
            select_appearance_theme(theme, &on_click);
        });
        grid.add(&card.button);
        selection.grid_cards.borrow_mut().push(card);
    }
    grid.show_all();
}

#[derive(Clone)]
struct ThemeCard {
    button: gtk::Button,
    preview: gtk::Box,
    label: gtk::Label,
    theme_id: Rc<RefCell<Option<String>>>,
}

#[derive(Clone)]
struct ThemeSelection {
    themes: Rc<Vec<Theme>>,
    grid_cards: Rc<RefCell<Vec<ThemeCard>>>,
    featured_cards: Rc<Vec<ThemeCard>>,
    active_id: Rc<RefCell<Option<String>>>,
    recent_ids: Rc<RefCell<Vec<String>>>,
    main_status: gtk::Label,
    grid_status: gtk::Label,
    kind: AppearanceThemeKind,
}

fn select_appearance_theme(theme: &Theme, selection: &ThemeSelection) {
    if selection.active_id.borrow().as_deref() == Some(theme.id.as_str()) {
        return;
    }
    match selection.kind.apply(&theme.id) {
        Ok(()) => {
            *selection.active_id.borrow_mut() = Some(theme.id.clone());
            remember_theme(&theme.id, &selection.recent_ids, selection.kind);
            for card in selection.grid_cards.borrow().iter() {
                set_card_selected(
                    card,
                    card.theme_id.borrow().as_deref() == Some(theme.id.as_str()),
                );
            }
            refresh_recent_cards(
                &selection.featured_cards,
                &selection.themes,
                &selection.recent_ids,
                &selection.active_id,
                selection.kind,
            );
            selection.main_status.set_text("");
            selection.main_status.hide();
            selection.grid_status.set_text("");
            selection.grid_status.hide();
        }
        Err(error) => {
            selection.grid_status.set_text(&error);
            selection.grid_status.show();
        }
    }
}

fn refresh_recent_cards(
    cards: &[ThemeCard],
    themes: &[Theme],
    recent_ids: &Rc<RefCell<Vec<String>>>,
    active_id: &Rc<RefCell<Option<String>>>,
    kind: AppearanceThemeKind,
) {
    let recent = recent_ids.borrow();
    let active = active_id.borrow();
    for (index, card) in cards.iter().enumerate() {
        let theme = recent
            .get(index)
            .and_then(|id| themes.iter().find(|theme| &theme.id == id));
        if let Some(theme) = theme {
            *card.theme_id.borrow_mut() = Some(theme.id.clone());
            card.label.set_text(&theme.name);
            card.button.set_tooltip_text(Some(&format!("Select {}", theme.name)));
            populate_theme_preview(&card.preview, Some(&theme.id), kind);
            set_card_selected(card, active.as_deref() == Some(theme.id.as_str()));
            card.button.set_no_show_all(false);
            card.button.show_all();
        } else {
            *card.theme_id.borrow_mut() = None;
            card.button.set_no_show_all(true);
            card.button.hide();
        }
    }
}

fn set_card_selected(card: &ThemeCard, selected: bool) {
    let context = card.button.style_context();
    if selected {
        context.add_class("selected");
    } else {
        context.remove_class("selected");
    }
}

fn initial_recent_themes(
    themes: &[Theme],
    current_id: Option<&str>,
    kind: AppearanceThemeKind,
) -> Vec<String> {
    let mut recent = std::fs::read_to_string(recent_themes_file(kind))
        .unwrap_or_default()
        .lines()
        .map(str::trim)
        .filter(|id| themes.iter().any(|theme| theme.id == *id))
        .map(str::to_owned)
        .fold(Vec::new(), |mut ids, id| {
            if !ids.contains(&id) && ids.len() < 3 {
                ids.push(id);
            }
            ids
        });

    if let Some(current_id) = current_id.filter(|id| themes.iter().any(|theme| theme.id == *id)) {
        recent.retain(|id| id != current_id);
        recent.insert(0, current_id.to_owned());
    }
    for theme in themes {
        if recent.len() == 3 {
            break;
        }
        if !recent.contains(&theme.id) {
            recent.push(theme.id.clone());
        }
    }
    recent.truncate(3);
    persist_recent_themes(&recent, kind);
    recent
}

fn remember_theme(
    theme_id: &str,
    recent_ids: &Rc<RefCell<Vec<String>>>,
    kind: AppearanceThemeKind,
) {
    let recent = {
        let mut recent = recent_ids.borrow_mut();
        recent.retain(|id| id != theme_id);
        recent.insert(0, theme_id.to_owned());
        recent.truncate(3);
        recent.clone()
    };
    persist_recent_themes(&recent, kind);
}

fn recent_themes_file(kind: AppearanceThemeKind) -> PathBuf {
    let config_home = std::env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|home| PathBuf::from(home).join(".config")))
        .unwrap_or_else(|| PathBuf::from(".config"));
    let name = match kind {
        AppearanceThemeKind::Icon => "recent-icon-themes",
        AppearanceThemeKind::Cursor => "recent-cursor-themes",
    };
    config_home.join("aurel-settings").join(name)
}

fn persist_recent_themes(recent: &[String], kind: AppearanceThemeKind) {
    let path = recent_themes_file(kind);
    let Some(parent) = path.parent() else { return };
    if std::fs::create_dir_all(parent).is_err() {
        return;
    }
    let mut contents = recent.join("\n");
    if !contents.is_empty() {
        contents.push('\n');
    }
    let _ = std::fs::write(path, contents);
}

fn theme_card(
    name: &str,
    theme_id: Option<&str>,
    selected: bool,
    kind: AppearanceThemeKind,
) -> ThemeCard {
    let button = gtk::Button::new();
    button.set_size_request(164, 164);
    button.style_context().add_class("appearance-theme-card");
    if selected {
        button.style_context().add_class("selected");
    }

    let content = gtk::Box::new(gtk::Orientation::Vertical, 8);
    content.set_halign(gtk::Align::Center);
    content.set_valign(gtk::Align::Center);
    let preview = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    preview.set_halign(gtk::Align::Center);
    preview.set_valign(gtk::Align::Center);
    preview.set_vexpand(false);
    preview.set_size_request(-1, 40);
    populate_theme_preview(&preview, theme_id, kind);
    content.pack_start(&preview, false, false, 0);

    let label = gtk::Label::new(Some(name));
    label.set_justify(gtk::Justification::Center);
    label.set_line_wrap(true);
    label.set_max_width_chars(18);
    label.set_lines(2);
    content.pack_end(&label, false, false, 0);
    button.add(&content);
    ThemeCard {
        button,
        preview,
        label,
        theme_id: Rc::new(RefCell::new(theme_id.map(str::to_owned))),
    }
}

fn view_more_card() -> gtk::Button {
    let button = gtk::Button::new();
    button.set_size_request(164, 164);
    button.style_context().add_class("appearance-theme-card");
    let content = gtk::Box::new(gtk::Orientation::Vertical, 10);
    content.set_valign(gtk::Align::Center);
    content.pack_start(
        &gtk::Image::from_icon_name(Some("view-grid-symbolic"), gtk::IconSize::Dialog),
        false,
        false,
        0,
    );
    content.pack_start(&gtk::Label::new(Some("View more")), false, false, 0);
    button.add(&content);
    button
}

fn populate_theme_preview(
    preview: &gtk::Box,
    theme_id: Option<&str>,
    kind: AppearanceThemeKind,
) {
    let preview = preview.clone();
    let theme_id = theme_id.map(str::to_owned);
    for child in preview.children() {
        preview.remove(&child);
    }
    let placeholders = match kind {
        AppearanceThemeKind::Icon => 3,
        AppearanceThemeKind::Cursor => 2,
    };
    for _ in 0..placeholders {
        preview.pack_start(&crate::widgets::skeleton(36, 36), false, false, 0);
    }
    preview.show_all();
    // Loading theme images is slow; do it one card at a time when GTK is idle.
    gtk::glib::idle_add_local_once(move || match kind {
        AppearanceThemeKind::Icon => populate_icon_preview(&preview, theme_id.as_deref()),
        AppearanceThemeKind::Cursor => populate_cursor_preview(&preview, theme_id.as_deref()),
    });
}

fn populate_icon_preview(preview: &gtk::Box, theme_id: Option<&str>) {
    for child in preview.children() {
        preview.remove(&child);
    }

    let icon_names: [&[&str]; 3] = [
        &["folder", "folder-open", "folder-symbolic"],
        &["text-x-generic", "document-open", "text-x-generic-symbolic"],
        &["preferences-system", "preferences-other", "settings"],
    ];
    // The theme is only opened if some icon is missing from the cache.
    let index = theme_id.and_then(icon_theme_index);
    let mut theme = None;
    let mut added = 0;
    for names in icon_names {
        let image = if let Some(theme_id) = theme_id {
            let entry = index
                .as_deref()
                .and_then(|index| crate::cache::entry(index, names[0]));
            entry
                .as_deref()
                .and_then(crate::cache::load)
                .or_else(|| {
                    let theme = theme.get_or_insert_with(|| icon_theme_for(theme_id));
                    let pixbuf = names.iter().find_map(|name| {
                        theme
                            .load_icon(name, 36, gtk::IconLookupFlags::FORCE_SIZE)
                            .ok()
                            .flatten()
                    })?;
                    if let Some(entry) = entry.as_deref() {
                        crate::cache::store(entry, &pixbuf);
                    }
                    Some(pixbuf)
                })
                .map(|pixbuf| gtk::Image::from_pixbuf(Some(&pixbuf)))
        } else {
            names
                .first()
                .map(|name| gtk::Image::from_icon_name(Some(name), gtk::IconSize::Dialog))
        };
        if let Some(image) = image {
            preview.pack_start(&image, false, false, 0);
            added += 1;
        }
    }
    if added == 0 {
        preview.pack_start(
            &gtk::Label::new(Some("Preview unavailable")),
            false,
            false,
            0,
        );
    }
    preview.show_all();
}

fn populate_cursor_preview(preview: &gtk::Box, theme_id: Option<&str>) {
    for child in preview.children() {
        preview.remove(&child);
    }

    let mut added = 0;
    if let Some(theme_id) = theme_id {
        for cursor_name in ["left_ptr", "hand2"] {
            if let Some(pixbuf) = cursor_theme_pixbuf(theme_id, cursor_name, 40) {
                let image = gtk::Image::from_pixbuf(Some(&pixbuf));
                image.set_size_request(40, 40);
                preview.pack_start(&image, false, false, 0);
                added += 1;
            }
        }
    }
    if added == 0 {
        preview.pack_start(
            &gtk::Label::new(Some("Preview unavailable")),
            false,
            false,
            0,
        );
    }
    preview.show_all();
}

fn cursor_theme_pixbuf(theme_name: &str, cursor_name: &str, size: i32) -> Option<gtk::gdk_pixbuf::Pixbuf> {
    let theme_name = CString::new(theme_name).ok()?;
    let cursor_name = CString::new(cursor_name).ok()?;
    let image = unsafe {
        XcursorLibraryLoadImage(cursor_name.as_ptr(), theme_name.as_ptr(), size)
    };
    if image.is_null() {
        return None;
    }

    let pixbuf = unsafe {
        let image_data = &*image;
        let width = image_data.width as usize;
        let height = image_data.height as usize;
        let pixels_len = width.checked_mul(height);
        if width == 0
            || height == 0
            || width > 512
            || height > 512
            || image_data.pixels.is_null()
            || pixels_len.is_none()
        {
            None
        } else {
            let pixels = std::slice::from_raw_parts(image_data.pixels, pixels_len.unwrap());
            let mut rgba = Vec::with_capacity(pixels.len() * 4);
            for pixel in pixels {
                rgba.extend_from_slice(&[
                    ((pixel >> 16) & 0xff) as u8,
                    ((pixel >> 8) & 0xff) as u8,
                    (pixel & 0xff) as u8,
                    ((pixel >> 24) & 0xff) as u8,
                ]);
            }
            let bytes = gtk::glib::Bytes::from_owned(rgba);
            Some(gtk::gdk_pixbuf::Pixbuf::from_bytes(
                &bytes,
                gtk::gdk_pixbuf::Colorspace::Rgb,
                true,
                8,
                width as i32,
                height as i32,
                (width * 4) as i32,
            ))
        }
    };
    unsafe { XcursorImageDestroy(image) };
    pixbuf
}

fn icon_theme_index(theme_id: &str) -> Option<PathBuf> {
    let mut search = vec![gtk::glib::home_dir().join(".icons")];
    search.push(gtk::glib::user_data_dir().join("icons"));
    search.extend(gtk::glib::system_data_dirs().into_iter().map(|dir| dir.join("icons")));
    search
        .into_iter()
        .map(|dir| dir.join(theme_id).join("index.theme"))
        .find(|index| index.is_file())
}

fn icon_theme_for(theme_id: &str) -> gtk::IconTheme {
    let theme = gtk::IconTheme::new();
    if let Some(screen) = gtk::gdk::Screen::default() {
        theme.set_screen(&screen);
    }
    theme.set_custom_theme(Some(theme_id));
    theme
}

fn style_choice(
    button: gtk::RadioButton,
    label: &str,
    wallpaper: Option<&Wallpaper>,
    dark: bool,
) -> gtk::RadioButton {
    button.set_mode(false);
    button.set_hexpand(true);
    button.set_can_focus(true);
    button.set_focus_on_click(false);
    button.style_context().add_class("appearance-style-choice");

    let content = gtk::Box::new(gtk::Orientation::Vertical, 10);
    content.set_halign(gtk::Align::Center);
    let preview = gtk::Overlay::new();
    preview.set_size_request(208, 117);
    if let Some(image) = wallpaper {
        let image_area = gtk::DrawingArea::new();
        image_area.set_size_request(208, 117);
        image_area.style_context().add_class("skeleton");
        image.areas.borrow_mut().push(image_area.clone());
        let image = image.image.clone();
        image_area.connect_draw(move |area, context| {
            let width = area.allocated_width() as f64;
            let height = area.allocated_height() as f64;
            let radius = 10.0;
            let Some(image) = image.borrow().clone() else {
                gtk::render_background(&area.style_context(), context, 0.0, 0.0, width, height);
                return gtk::glib::Propagation::Proceed;
            };
            let image_width = image.width() as f64;
            let image_height = image.height() as f64;
            if width <= 0.0 || height <= 0.0 || image_width <= 0.0 || image_height <= 0.0 {
                return gtk::glib::Propagation::Proceed;
            }
            let scale = (width / image_width).max(height / image_height);
            let offset_x = (width - image_width * scale) / 2.0;
            let offset_y = (height - image_height * scale) / 2.0;

            let _ = context.save();
            rounded_rectangle(context, width, height, radius);
            context.clip();
            context.translate(offset_x, offset_y);
            context.scale(scale, scale);
            context.set_source_pixbuf(&image, 0.0, 0.0);
            let _ = context.paint();
            let _ = context.restore();
            gtk::glib::Propagation::Proceed
        });
        preview.add(&image_area);
    }
    if preview.child().is_none() {
        let fallback = gtk::Box::new(gtk::Orientation::Vertical, 0);
        fallback.style_context().add_class("style-preview-no-wallpaper");
        preview.add(&fallback);
    }
    add_preview_window(
        &preview,
        gtk::Align::End,
        gtk::Align::Start,
        12,
        12,
        PreviewSurface::Deep,
    );
    add_preview_window(
        &preview,
        gtk::Align::Start,
        gtk::Align::End,
        12,
        12,
        if dark {
            PreviewSurface::Dark
        } else {
            PreviewSurface::Light
        },
    );
    let preview_frame = gtk::Frame::new(None);
    preview_frame.set_shadow_type(gtk::ShadowType::None);
    preview_frame.style_context().add_class("style-preview");
    preview_frame.add(&preview);
    let preview_frame_weak = preview_frame.downgrade();
    button.connect_toggled(move |button| {
        if let Some(frame) = preview_frame_weak.upgrade() {
            if button.is_active() {
                frame.style_context().add_class("selected");
            } else {
                frame.style_context().remove_class("selected");
            }
        }
    });

    let preview_click = gtk::EventBox::new();
    preview_click.add_events(gtk::gdk::EventMask::BUTTON_PRESS_MASK);
    preview_click.add(&preview_frame);
    let weak_button = button.downgrade();
    preview_click.connect_button_press_event(move |_, _| {
        if let Some(button) = weak_button.upgrade() {
            button.set_active(true);
        }
        gtk::glib::Propagation::Proceed
    });
    preview_click.set_halign(gtk::Align::Center);
    preview_click.set_can_focus(false);
    content.pack_start(&preview_click, false, false, 0);

    let caption = gtk::Label::new(Some(label));
    caption.set_xalign(0.5);
    caption.set_halign(gtk::Align::Center);
    caption.style_context().add_class("appearance-style-caption");
    content.pack_start(&caption, false, false, 0);
    button.add(&content);
    button
}

#[derive(Clone, Default)]
struct Wallpaper {
    image: Rc<RefCell<Option<gtk::gdk_pixbuf::Pixbuf>>>,
    /// Preview areas showing a skeleton until the image arrives.
    areas: Rc<RefCell<Vec<gtk::DrawingArea>>>,
}

fn load_wallpaper(path: &std::path::Path, wallpaper: Wallpaper) {
    crate::widgets::load_image(path, 208, 117, move |pixbuf| {
        *wallpaper.image.borrow_mut() = pixbuf;
        for area in wallpaper.areas.borrow().iter() {
            area.style_context().remove_class("skeleton");
            area.queue_draw();
        }
    });
}

fn rounded_rectangle(context: &gtk::cairo::Context, width: f64, height: f64, radius: f64) {
    use std::f64::consts::FRAC_PI_2;

    context.new_sub_path();
    context.arc(width - radius, height - radius, radius, 0.0, FRAC_PI_2);
    context.arc(radius, height - radius, radius, FRAC_PI_2, 2.0 * FRAC_PI_2);
    context.arc(radius, radius, radius, 2.0 * FRAC_PI_2, 3.0 * FRAC_PI_2);
    context.arc(width - radius, radius, radius, 3.0 * FRAC_PI_2, 2.0 * std::f64::consts::PI);
    context.close_path();
}

#[derive(Clone, Copy)]
enum PreviewSurface {
    Light,
    Dark,
    Deep,
}

fn add_preview_window(
    overlay: &gtk::Overlay,
    horizontal: gtk::Align,
    vertical: gtk::Align,
    horizontal_margin: i32,
    vertical_margin: i32,
    surface: PreviewSurface,
) {
    let window = gtk::Box::new(gtk::Orientation::Vertical, 0);
    window.set_size_request(108, 66);
    let class = match surface {
        PreviewSurface::Light => "style-preview-window-light",
        PreviewSurface::Dark => "style-preview-window-dark",
        PreviewSurface::Deep => "style-preview-window-deep",
    };
    window.style_context().add_class(class);
    apply_preview_surface(&window, surface);
    overlay.add_overlay(&window);
    window.set_halign(horizontal);
    window.set_valign(vertical);
    if horizontal == gtk::Align::Start {
        window.set_margin_start(horizontal_margin + 2);
    } else {
        window.set_margin_end(horizontal_margin + 2);
    }
    if vertical == gtk::Align::Start {
        window.set_margin_top(vertical_margin + 2);
    } else {
        window.set_margin_bottom(vertical_margin + 2);
    }
}

fn apply_preview_surface(window: &gtk::Box, surface: PreviewSurface) {
    let context = window.style_context();
    let (Some(base), Some(text)) = (
        context.lookup_color("theme_base_color"),
        context.lookup_color("theme_text_color"),
    ) else {
        return;
    };

    let luminance = |color: &gtk::gdk::RGBA| {
        0.2126 * color.red() + 0.7152 * color.green() + 0.0722 * color.blue()
    };
    let (light, dark_surface) = if luminance(&base) >= luminance(&text) {
        (base, text)
    } else {
        (text, base)
    };
    let selected = match surface {
        PreviewSurface::Light => light,
        PreviewSurface::Dark => gtk::gdk::RGBA::new(
            dark_surface.red() * 0.78,
            dark_surface.green() * 0.78,
            dark_surface.blue() * 0.78,
            dark_surface.alpha(),
        ),
        PreviewSurface::Deep => gtk::gdk::RGBA::new(
            dark_surface.red() * 0.52,
            dark_surface.green() * 0.52,
            dark_surface.blue() * 0.52,
            dark_surface.alpha(),
        ),
    };
    let css_color = format!(
        "rgba({:.0}, {:.0}, {:.0}, {:.3})",
        selected.red() * 255.0,
        selected.green() * 255.0,
        selected.blue() * 255.0,
        selected.alpha()
    );
    let class = match surface {
        PreviewSurface::Light => "style-preview-window-light",
        PreviewSurface::Dark => "style-preview-window-dark",
        PreviewSurface::Deep => "style-preview-window-deep",
    };
    let provider = gtk::CssProvider::new();
    let css = format!(".{class} {{ background-color: {css_color}; }}");
    if let Err(error) = provider.load_from_data(css.as_bytes()) {
        eprintln!("Could not style the {class} preview: {error}");
        return;
    }
    context.add_provider(&provider, gtk::STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
}

fn section_heading(body: &gtk::Box, title: &str) {
    let heading = gtk::Label::new(None);
    heading.set_markup(&format!("<b>{}</b>", gtk::glib::markup_escape_text(title)));
    heading.set_xalign(0.0);
    heading.set_margin_top(18);
    body.pack_start(&heading, false, false, 0);
}

fn theme_combo(themes: &[Theme], current: Option<&str>) -> gtk::ComboBoxText {
    let combo = crate::widgets::combo_box();
    crate::widgets::prevent_combo_wheel_change(&combo);
    for theme in themes {
        combo.append(Some(&theme.id), &theme.name);
    }
    if let Some(current) = current {
        combo.set_active_id(Some(current));
    }
    combo
}

fn setting_row(title: &str, control: &gtk::ComboBoxText) -> gtk::ListBoxRow {
    setting_row_widget(title, control)
}

fn setting_row_widget<W: IsA<gtk::Widget>>(title: &str, control: &W) -> gtk::ListBoxRow {
    let row = gtk::ListBoxRow::new();
    row.set_activatable(false);
    let content = gtk::Box::new(gtk::Orientation::Horizontal, 16);
    content.set_margin_start(14);
    content.set_margin_end(14);
    content.set_margin_top(10);
    content.set_margin_bottom(10);

    let title_label = gtk::Label::new(None);
    title_label.set_markup(&format!("<b>{}</b>", gtk::glib::markup_escape_text(title)));
    title_label.set_xalign(0.0);
    title_label.set_valign(gtk::Align::Center);
    content.pack_start(&title_label, true, true, 0);
    control.set_valign(gtk::Align::Center);
    content.pack_end(control, false, false, 0);
    row.add(&content);
    row
}

fn appearance_card() -> gtk::Frame {
    let frame = gtk::Frame::new(None);
    frame.style_context().add_class("appearance-card");
    frame
}

fn add_appearance_card(body: &gtk::Box, rows: Vec<gtk::ListBoxRow>) {
    let frame = appearance_card();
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
    body.pack_start(&frame, false, false, 0);
}

fn status_label(body: &gtk::Box) -> gtk::Label {
    let label = dim_label("");
    label.set_line_wrap(true);
    label.set_margin_start(6);
    label.set_margin_end(6);
    label.hide();
    body.pack_start(&label, false, false, 0);
    label
}

