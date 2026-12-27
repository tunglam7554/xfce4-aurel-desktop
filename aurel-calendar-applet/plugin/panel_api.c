#include "panel_api.h"

#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

static void *load_sym(void *lib, const char *name) {
    void *sym = dlsym(lib, name);
    if (!sym) {
        fprintf(stderr, "calendar-applet: missing symbol %s\n", name);
    }
    return sym;
}

#define LOAD(field, lib, name)         \
    do {                               \
        api->field = load_sym(lib, name); \
        if (!api->field) {             \
            return 0;                  \
        }                              \
    } while (0)

int panel_api_init(PanelApi *api) {
    memset(api, 0, sizeof(*api));
    api->lib_glib = dlopen("libglib-2.0.so.0", RTLD_LAZY);
    api->lib_gobject = dlopen("libgobject-2.0.so.0", RTLD_LAZY);
    api->lib_gtk = dlopen("libgtk-3.so.0", RTLD_LAZY);
    api->lib_pango = dlopen("libpango-1.0.so.0", RTLD_LAZY);
    api->lib_xfce = dlopen("libxfce4panel-2.0.so.4", RTLD_LAZY);
    api->lib_xfconf = dlopen("libxfconf-0.so.3", RTLD_LAZY);
    if (!api->lib_glib || !api->lib_gobject || !api->lib_gtk || !api->lib_pango ||
        !api->lib_xfce || !api->lib_xfconf) {
        fprintf(stderr, "calendar-applet: failed to dlopen GTK/XFCE4 panel libraries\n");
        return 0;
    }

    LOAD(g_free, api->lib_glib, "g_free");
    LOAD(g_strdup, api->lib_glib, "g_strdup");
    LOAD(g_strdup_printf, api->lib_glib, "g_strdup_printf");
    LOAD(g_markup_escape_text, api->lib_glib, "g_markup_escape_text");
    LOAD(g_timeout_add_seconds, api->lib_glib, "g_timeout_add_seconds");
    LOAD(g_timeout_add, api->lib_glib, "g_timeout_add");
    LOAD(g_source_remove, api->lib_glib, "g_source_remove");
    LOAD(g_spawn_command_line_async, api->lib_glib, "g_spawn_command_line_async");
    LOAD(g_mkdir_with_parents, api->lib_glib, "g_mkdir_with_parents");
    LOAD(g_get_user_config_dir, api->lib_glib, "g_get_user_config_dir");
    LOAD(g_get_user_data_dir, api->lib_glib, "g_get_user_data_dir");
    LOAD(g_get_user_cache_dir, api->lib_glib, "g_get_user_cache_dir");
    LOAD(g_file_test, api->lib_glib, "g_file_test");
    LOAD(g_list_free, api->lib_glib, "g_list_free");
    LOAD(g_error_free, api->lib_glib, "g_error_free");

    LOAD(g_key_file_new, api->lib_glib, "g_key_file_new");
    LOAD(g_key_file_free, api->lib_glib, "g_key_file_free");
    LOAD(g_key_file_load_from_file, api->lib_glib, "g_key_file_load_from_file");
    LOAD(g_key_file_save_to_file, api->lib_glib, "g_key_file_save_to_file");
    LOAD(g_key_file_has_key, api->lib_glib, "g_key_file_has_key");
    LOAD(g_key_file_get_boolean, api->lib_glib, "g_key_file_get_boolean");
    LOAD(g_key_file_set_boolean, api->lib_glib, "g_key_file_set_boolean");
    LOAD(g_key_file_get_string, api->lib_glib, "g_key_file_get_string");
    LOAD(g_key_file_set_string, api->lib_glib, "g_key_file_set_string");

    LOAD(g_object_new, api->lib_gobject, "g_object_new");
    LOAD(g_signal_connect_data, api->lib_gobject, "g_signal_connect_data");
    LOAD(g_object_set_data, api->lib_gobject, "g_object_set_data");
    LOAD(g_object_get_data, api->lib_gobject, "g_object_get_data");
    LOAD(g_object_unref, api->lib_gobject, "g_object_unref");

    LOAD(gtk_window_new, api->lib_gtk, "gtk_window_new");
    LOAD(gtk_window_set_title, api->lib_gtk, "gtk_window_set_title");
    LOAD(gtk_window_present, api->lib_gtk, "gtk_window_present");
    LOAD(gtk_box_new, api->lib_gtk, "gtk_box_new");
    LOAD(gtk_box_pack_start, api->lib_gtk, "gtk_box_pack_start");
    LOAD(gtk_box_pack_end, api->lib_gtk, "gtk_box_pack_end");
    LOAD(gtk_grid_new, api->lib_gtk, "gtk_grid_new");
    LOAD(gtk_grid_attach, api->lib_gtk, "gtk_grid_attach");
    LOAD(gtk_grid_set_row_spacing, api->lib_gtk, "gtk_grid_set_row_spacing");
    LOAD(gtk_grid_set_column_spacing, api->lib_gtk, "gtk_grid_set_column_spacing");
    LOAD(gtk_container_add, api->lib_gtk, "gtk_container_add");
    LOAD(gtk_container_remove, api->lib_gtk, "gtk_container_remove");
    LOAD(gtk_container_get_children, api->lib_gtk, "gtk_container_get_children");
    LOAD(gtk_container_set_border_width, api->lib_gtk, "gtk_container_set_border_width");
    LOAD(gtk_button_new, api->lib_gtk, "gtk_button_new");
    LOAD(gtk_button_new_with_label, api->lib_gtk, "gtk_button_new_with_label");
    LOAD(gtk_button_set_label, api->lib_gtk, "gtk_button_set_label");
    LOAD(gtk_button_set_relief, api->lib_gtk, "gtk_button_set_relief");
    LOAD(gtk_toggle_button_new, api->lib_gtk, "gtk_toggle_button_new");
    LOAD(gtk_toggle_button_new_with_label, api->lib_gtk, "gtk_toggle_button_new_with_label");
    LOAD(gtk_toggle_button_get_active, api->lib_gtk, "gtk_toggle_button_get_active");
    LOAD(gtk_toggle_button_set_active, api->lib_gtk, "gtk_toggle_button_set_active");
    LOAD(gtk_check_button_new, api->lib_gtk, "gtk_check_button_new");
    LOAD(gtk_switch_new, api->lib_gtk, "gtk_switch_new");
    LOAD(gtk_switch_get_active, api->lib_gtk, "gtk_switch_get_active");
    LOAD(gtk_switch_set_active, api->lib_gtk, "gtk_switch_set_active");
    LOAD(gtk_entry_new, api->lib_gtk, "gtk_entry_new");
    LOAD(gtk_entry_get_text, api->lib_gtk, "gtk_entry_get_text");
    LOAD(gtk_entry_set_text, api->lib_gtk, "gtk_entry_set_text");
    LOAD(gtk_entry_set_placeholder_text, api->lib_gtk, "gtk_entry_set_placeholder_text");
    LOAD(gtk_entry_set_width_chars, api->lib_gtk, "gtk_entry_set_width_chars");
    LOAD(gtk_entry_set_max_length, api->lib_gtk, "gtk_entry_set_max_length");
    LOAD(gtk_label_new, api->lib_gtk, "gtk_label_new");
    LOAD(gtk_label_set_text, api->lib_gtk, "gtk_label_set_text");
    LOAD(gtk_label_set_markup, api->lib_gtk, "gtk_label_set_markup");
    LOAD(gtk_label_set_width_chars, api->lib_gtk, "gtk_label_set_width_chars");
    LOAD(gtk_label_set_xalign, api->lib_gtk, "gtk_label_set_xalign");
    LOAD(gtk_label_set_line_wrap, api->lib_gtk, "gtk_label_set_line_wrap");
    LOAD(gtk_label_set_line_wrap_mode, api->lib_gtk, "gtk_label_set_line_wrap_mode");
    LOAD(gtk_label_set_lines, api->lib_gtk, "gtk_label_set_lines");
    LOAD(gtk_label_set_single_line_mode, api->lib_gtk, "gtk_label_set_single_line_mode");
    LOAD(gtk_label_set_max_width_chars, api->lib_gtk, "gtk_label_set_max_width_chars");
    LOAD(gtk_label_set_ellipsize, api->lib_gtk, "gtk_label_set_ellipsize");
    LOAD(gtk_label_set_justify, api->lib_gtk, "gtk_label_set_justify");
    LOAD(gtk_label_get_layout, api->lib_gtk, "gtk_label_get_layout");
    LOAD(pango_layout_is_ellipsized, api->lib_pango, "pango_layout_is_ellipsized");
    LOAD(gtk_image_new_from_icon_name, api->lib_gtk, "gtk_image_new_from_icon_name");
    LOAD(gtk_image_set_from_icon_name, api->lib_gtk, "gtk_image_set_from_icon_name");
    LOAD(gtk_image_set_pixel_size, api->lib_gtk, "gtk_image_set_pixel_size");
    LOAD(gtk_scrolled_window_new, api->lib_gtk, "gtk_scrolled_window_new");
    LOAD(gtk_scrolled_window_set_policy, api->lib_gtk, "gtk_scrolled_window_set_policy");
    LOAD(gtk_stack_new, api->lib_gtk, "gtk_stack_new");
    LOAD(gtk_stack_add_named, api->lib_gtk, "gtk_stack_add_named");
    LOAD(gtk_stack_set_visible_child_name, api->lib_gtk, "gtk_stack_set_visible_child_name");
    LOAD(gtk_stack_set_transition_type, api->lib_gtk, "gtk_stack_set_transition_type");
    LOAD(gtk_stack_set_vhomogeneous, api->lib_gtk, "gtk_stack_set_vhomogeneous");
    LOAD(gtk_stack_set_hhomogeneous, api->lib_gtk, "gtk_stack_set_hhomogeneous");
    LOAD(gtk_spin_button_new_with_range, api->lib_gtk, "gtk_spin_button_new_with_range");
    LOAD(gtk_spin_button_get_value_as_int, api->lib_gtk, "gtk_spin_button_get_value_as_int");
    LOAD(gtk_spin_button_set_value, api->lib_gtk, "gtk_spin_button_set_value");
    LOAD(gtk_separator_new, api->lib_gtk, "gtk_separator_new");
    LOAD(gtk_frame_new, api->lib_gtk, "gtk_frame_new");
    LOAD(gtk_frame_set_shadow_type, api->lib_gtk, "gtk_frame_set_shadow_type");
    LOAD(gtk_orientable_set_orientation, api->lib_gtk, "gtk_orientable_set_orientation");
    LOAD(gtk_widget_show, api->lib_gtk, "gtk_widget_show");
    LOAD(gtk_widget_hide, api->lib_gtk, "gtk_widget_hide");
    LOAD(gtk_widget_show_all, api->lib_gtk, "gtk_widget_show_all");
    LOAD(gtk_widget_destroy, api->lib_gtk, "gtk_widget_destroy");
    LOAD(gtk_widget_get_visible, api->lib_gtk, "gtk_widget_get_visible");
    LOAD(gtk_widget_set_no_show_all, api->lib_gtk, "gtk_widget_set_no_show_all");
    LOAD(gtk_widget_set_sensitive, api->lib_gtk, "gtk_widget_set_sensitive");
    LOAD(gtk_widget_set_opacity, api->lib_gtk, "gtk_widget_set_opacity");
    LOAD(gtk_widget_set_margin_start, api->lib_gtk, "gtk_widget_set_margin_start");
    LOAD(gtk_widget_set_margin_end, api->lib_gtk, "gtk_widget_set_margin_end");
    LOAD(gtk_widget_set_margin_bottom, api->lib_gtk, "gtk_widget_set_margin_bottom");
    LOAD(gtk_widget_set_size_request, api->lib_gtk, "gtk_widget_set_size_request");
    LOAD(gtk_widget_set_halign, api->lib_gtk, "gtk_widget_set_halign");
    LOAD(gtk_widget_set_valign, api->lib_gtk, "gtk_widget_set_valign");
    LOAD(gtk_widget_set_hexpand, api->lib_gtk, "gtk_widget_set_hexpand");
    LOAD(gtk_widget_set_vexpand, api->lib_gtk, "gtk_widget_set_vexpand");
    LOAD(gtk_widget_set_tooltip_text, api->lib_gtk, "gtk_widget_set_tooltip_text");
    LOAD(gtk_widget_set_tooltip_markup, api->lib_gtk, "gtk_widget_set_tooltip_markup");
    LOAD(gtk_widget_grab_focus, api->lib_gtk, "gtk_widget_grab_focus");
    LOAD(gtk_widget_get_style_context, api->lib_gtk, "gtk_widget_get_style_context");
    LOAD(gtk_style_context_add_class, api->lib_gtk, "gtk_style_context_add_class");
    LOAD(gtk_style_context_remove_class, api->lib_gtk, "gtk_style_context_remove_class");
    LOAD(gtk_style_context_get_state, api->lib_gtk, "gtk_style_context_get_state");
    LOAD(gtk_style_context_get_color, api->lib_gtk, "gtk_style_context_get_color");
    LOAD(gtk_style_context_add_provider_for_screen, api->lib_gtk, "gtk_style_context_add_provider_for_screen");
    LOAD(gtk_css_provider_new, api->lib_gtk, "gtk_css_provider_new");
    LOAD(gtk_css_provider_load_from_data, api->lib_gtk, "gtk_css_provider_load_from_data");
    LOAD(gtk_show_about_dialog, api->lib_gtk, "gtk_show_about_dialog");
    LOAD(gdk_screen_get_default, api->lib_gtk, "gdk_screen_get_default");
    LOAD(gdk_screen_get_rgba_visual, api->lib_gtk, "gdk_screen_get_rgba_visual");
    LOAD(gtk_widget_set_visual, api->lib_gtk, "gtk_widget_set_visual");
    LOAD(gtk_widget_set_app_paintable, api->lib_gtk, "gtk_widget_set_app_paintable");
    LOAD(gtk_window_get_type, api->lib_gtk, "gtk_window_get_type");
    LOAD(gtk_popover_get_type, api->lib_gtk, "gtk_popover_get_type");
    LOAD(gtk_menu_get_type, api->lib_gtk, "gtk_menu_get_type");
    LOAD(gtk_widget_path_new, api->lib_gtk, "gtk_widget_path_new");
    LOAD(gtk_widget_path_free, api->lib_gtk, "gtk_widget_path_free");
    LOAD(gtk_widget_path_append_type, api->lib_gtk, "gtk_widget_path_append_type");
    LOAD(gtk_widget_path_iter_set_object_name, api->lib_gtk, "gtk_widget_path_iter_set_object_name");
    LOAD(gtk_widget_path_iter_add_class, api->lib_gtk, "gtk_widget_path_iter_add_class");
    LOAD(gtk_style_context_new, api->lib_gtk, "gtk_style_context_new");
    LOAD(gtk_style_context_set_screen, api->lib_gtk, "gtk_style_context_set_screen");
    LOAD(gtk_style_context_set_path, api->lib_gtk, "gtk_style_context_set_path");
    LOAD(gtk_style_context_get, api->lib_gtk, "gtk_style_context_get");

    LOAD(xfce_panel_plugin_get_type, api->lib_xfce, "xfce_panel_plugin_get_type");
    LOAD(xfce_panel_create_toggle_button, api->lib_xfce, "xfce_panel_create_toggle_button");
    LOAD(xfce_panel_plugin_add_action_widget, api->lib_xfce, "xfce_panel_plugin_add_action_widget");
    LOAD(xfce_panel_plugin_get_icon_size, api->lib_xfce, "xfce_panel_plugin_get_icon_size");
    LOAD(xfce_panel_plugin_get_orientation, api->lib_xfce, "xfce_panel_plugin_get_orientation");
    LOAD(xfce_panel_plugin_menu_show_about, api->lib_xfce, "xfce_panel_plugin_menu_show_about");
    LOAD(xfce_panel_plugin_menu_show_configure, api->lib_xfce, "xfce_panel_plugin_menu_show_configure");
    LOAD(xfce_panel_plugin_popup_window, api->lib_xfce, "xfce_panel_plugin_popup_window");

    LOAD(xfconf_init, api->lib_xfconf, "xfconf_init");
    LOAD(xfconf_channel_new, api->lib_xfconf, "xfconf_channel_new");
    LOAD(xfconf_channel_get_bool, api->lib_xfconf, "xfconf_channel_get_bool");
    LOAD(xfconf_channel_set_bool, api->lib_xfconf, "xfconf_channel_set_bool");

    api->lib_sqlite = dlopen("libsqlite3.so.0", RTLD_LAZY);
    if (api->lib_sqlite) {
        api->sqlite3_open_v2 = load_sym(api->lib_sqlite, "sqlite3_open_v2");
        api->sqlite3_close = load_sym(api->lib_sqlite, "sqlite3_close");
        api->sqlite3_busy_timeout = load_sym(api->lib_sqlite, "sqlite3_busy_timeout");
        api->sqlite3_prepare_v2 = load_sym(api->lib_sqlite, "sqlite3_prepare_v2");
        api->sqlite3_step = load_sym(api->lib_sqlite, "sqlite3_step");
        api->sqlite3_finalize = load_sym(api->lib_sqlite, "sqlite3_finalize");
        api->sqlite3_bind_text = load_sym(api->lib_sqlite, "sqlite3_bind_text");
        api->sqlite3_column_text = load_sym(api->lib_sqlite, "sqlite3_column_text");
        api->sqlite3_column_int64 = load_sym(api->lib_sqlite, "sqlite3_column_int64");
        api->sqlite3_column_int = load_sym(api->lib_sqlite, "sqlite3_column_int");
        api->sqlite3_exec = load_sym(api->lib_sqlite, "sqlite3_exec");
    }

    return 1;
}
