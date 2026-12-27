#ifndef CALENDAR_PANEL_API_H
#define CALENDAR_PANEL_API_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef int gboolean;
typedef int gint;
typedef unsigned int guint;
typedef unsigned long gulong;
typedef uintptr_t GType;
typedef void *gpointer;
typedef const char gchar;
typedef void (*GCallback)(void);
typedef gboolean (*GSourceFunc)(gpointer data);

typedef struct _GList {
    gpointer data;
    struct _GList *next;
    struct _GList *prev;
} GList;

typedef struct {
    void *lib_glib;
    void *lib_gobject;
    void *lib_gtk;
    void *lib_pango;
    void *lib_xfce;
    void *lib_xfconf;
    void *lib_sqlite;

    /* GLib */
    void (*g_free)(gpointer mem);
    char *(*g_strdup)(const char *str);
    char *(*g_strdup_printf)(const char *format, ...);
    char *(*g_markup_escape_text)(const char *text, ssize_t length);
    guint (*g_timeout_add_seconds)(guint interval, GSourceFunc function, gpointer data);
    guint (*g_timeout_add)(guint interval, GSourceFunc function, gpointer data);
    gboolean (*g_source_remove)(guint tag);
    gboolean (*g_spawn_command_line_async)(const char *command_line, void **error);
    int (*g_mkdir_with_parents)(const char *pathname, int mode);
    const char *(*g_get_user_config_dir)(void);
    const char *(*g_get_user_data_dir)(void);
    const char *(*g_get_user_cache_dir)(void);
    gboolean (*g_file_test)(const char *filename, int test);
    void (*g_list_free)(GList *list);
    void (*g_error_free)(void *error);

    void *(*g_key_file_new)(void);
    void (*g_key_file_free)(void *key_file);
    gboolean (*g_key_file_load_from_file)(void *key_file, const char *file, int flags, void **error);
    gboolean (*g_key_file_save_to_file)(void *key_file, const char *filename, void **error);
    gboolean (*g_key_file_has_key)(void *key_file, const char *group_name, const char *key, void **error);
    gboolean (*g_key_file_get_boolean)(void *key_file, const char *group_name, const char *key, void **error);
    void (*g_key_file_set_boolean)(void *key_file, const char *group_name, const char *key, gboolean value);
    char *(*g_key_file_get_string)(void *key_file, const char *group_name, const char *key, void **error);
    void (*g_key_file_set_string)(void *key_file, const char *group_name, const char *key, const char *value);

    /* GObject */
    gpointer (*g_object_new)(GType object_type, const char *first_property_name, ...);
    gulong (*g_signal_connect_data)(
        gpointer instance,
        const char *detailed_signal,
        GCallback c_handler,
        gpointer data,
        void *destroy_data,
        int connect_flags);
    void (*g_object_set_data)(gpointer object, const char *key, gpointer data);
    gpointer (*g_object_get_data)(gpointer object, const char *key);
    void (*g_object_unref)(gpointer object);

    /* GTK3 & GDK3 */
    void *(*gtk_window_new)(int type);
    void (*gtk_window_set_title)(void *window, const char *title);
    void (*gtk_window_present)(void *window);
    void (*gtk_box_pack_start)(void *box, void *child, gboolean expand, gboolean fill, guint padding);
    void (*gtk_box_pack_end)(void *box, void *child, gboolean expand, gboolean fill, guint padding);
    void *(*gtk_box_new)(int orientation, gint spacing);
    void *(*gtk_grid_new)(void);
    void (*gtk_grid_attach)(void *grid, void *child, gint left, gint top, gint width, gint height);
    void (*gtk_grid_set_row_spacing)(void *grid, guint spacing);
    void (*gtk_grid_set_column_spacing)(void *grid, guint spacing);
    void (*gtk_container_add)(void *container, void *widget);
    void (*gtk_container_remove)(void *container, void *widget);
    GList *(*gtk_container_get_children)(void *container);
    void (*gtk_container_set_border_width)(void *container, guint border_width);
    void *(*gtk_button_new)(void);
    void *(*gtk_button_new_with_label)(const char *label);
    void (*gtk_button_set_label)(void *button, const char *label);
    void (*gtk_button_set_relief)(void *button, int relief);
    void *(*gtk_toggle_button_new)(void);
    void *(*gtk_toggle_button_new_with_label)(const char *label);
    gboolean (*gtk_toggle_button_get_active)(void *toggle_button);
    void (*gtk_toggle_button_set_active)(void *toggle_button, gboolean is_active);
    void *(*gtk_check_button_new)(void);
    void *(*gtk_switch_new)(void);
    gboolean (*gtk_switch_get_active)(void *sw);
    void (*gtk_switch_set_active)(void *sw, gboolean is_active);
    void *(*gtk_entry_new)(void);
    const char *(*gtk_entry_get_text)(void *entry);
    void (*gtk_entry_set_text)(void *entry, const char *text);
    void (*gtk_entry_set_placeholder_text)(void *entry, const char *text);
    void (*gtk_entry_set_width_chars)(void *entry, gint n_chars);
    void (*gtk_entry_set_max_length)(void *entry, gint max);
    void *(*gtk_label_new)(const char *str);
    void (*gtk_label_set_text)(void *label, const char *str);
    void (*gtk_label_set_markup)(void *label, const char *str);
    void (*gtk_label_set_width_chars)(void *label, gint n_chars);
    void (*gtk_label_set_xalign)(void *label, float xalign);
    void (*gtk_label_set_line_wrap)(void *label, gboolean wrap);
    void (*gtk_label_set_line_wrap_mode)(void *label, int wrap_mode);
    void (*gtk_label_set_lines)(void *label, gint lines);
    void (*gtk_label_set_single_line_mode)(void *label, gboolean single_line_mode);
    void (*gtk_label_set_max_width_chars)(void *label, gint n_chars);
    void (*gtk_label_set_ellipsize)(void *label, int mode);
    void (*gtk_label_set_justify)(void *label, int jtype);
    void *(*gtk_label_get_layout)(void *label);
    gboolean (*pango_layout_is_ellipsized)(void *layout);
    void *(*gtk_image_new_from_icon_name)(const char *icon_name, int size);
    void (*gtk_image_set_from_icon_name)(void *image, const char *icon_name, int size);
    void (*gtk_image_set_pixel_size)(void *image, gint pixel_size);
    void *(*gtk_scrolled_window_new)(void *hadjustment, void *vadjustment);
    void (*gtk_scrolled_window_set_policy)(void *scrolled_window, int hpolicy, int vpolicy);
    void *(*gtk_stack_new)(void);
    void (*gtk_stack_add_named)(void *stack, void *child, const char *name);
    void (*gtk_stack_set_visible_child_name)(void *stack, const char *name);
    void (*gtk_stack_set_transition_type)(void *stack, int transition);
    void (*gtk_stack_set_vhomogeneous)(void *stack, gboolean vhomogeneous);
    void (*gtk_stack_set_hhomogeneous)(void *stack, gboolean hhomogeneous);
    void *(*gtk_spin_button_new_with_range)(double min, double max, double step);
    gint (*gtk_spin_button_get_value_as_int)(void *spin_button);
    void (*gtk_spin_button_set_value)(void *spin_button, double value);
    void *(*gtk_separator_new)(int orientation);
    void *(*gtk_frame_new)(const char *label);
    void (*gtk_frame_set_shadow_type)(void *frame, int type);
    void (*gtk_orientable_set_orientation)(void *orientable, int orientation);
    void (*gtk_widget_show)(void *widget);
    void (*gtk_widget_hide)(void *widget);
    void (*gtk_widget_show_all)(void *widget);
    void (*gtk_widget_destroy)(void *widget);
    gboolean (*gtk_widget_get_visible)(void *widget);
    void (*gtk_widget_set_no_show_all)(void *widget, gboolean no_show_all);
    void (*gtk_widget_set_sensitive)(void *widget, gboolean sensitive);
    void (*gtk_widget_set_opacity)(void *widget, double opacity);
    void (*gtk_widget_set_margin_start)(void *widget, gint margin);
    void (*gtk_widget_set_margin_end)(void *widget, gint margin);
    void (*gtk_widget_set_margin_bottom)(void *widget, gint margin);
    void (*gtk_widget_set_size_request)(void *widget, gint width, gint height);
    void (*gtk_widget_set_halign)(void *widget, int align);
    void (*gtk_widget_set_valign)(void *widget, int align);
    void (*gtk_widget_set_hexpand)(void *widget, gboolean expand);
    void (*gtk_widget_set_vexpand)(void *widget, gboolean expand);
    void (*gtk_widget_set_tooltip_text)(void *widget, const char *text);
    void (*gtk_widget_set_tooltip_markup)(void *widget, const char *markup);
    void (*gtk_widget_grab_focus)(void *widget);
    void *(*gtk_widget_get_style_context)(void *widget);
    void (*gtk_style_context_add_class)(void *context, const char *class_name);
    void (*gtk_style_context_remove_class)(void *context, const char *class_name);
    int (*gtk_style_context_get_state)(void *context);
    void (*gtk_style_context_get_color)(void *context, int state, void *rgba);
    void (*gtk_style_context_add_provider_for_screen)(void *screen, void *provider, guint priority);
    void *(*gtk_css_provider_new)(void);
    gboolean (*gtk_css_provider_load_from_data)(void *provider, const char *data, ssize_t length, void **error);
    void (*gtk_show_about_dialog)(void *parent, const char *first_property_name, ...);
    void *(*gdk_screen_get_default)(void);
    void *(*gdk_screen_get_rgba_visual)(void *screen);
    void (*gtk_widget_set_visual)(void *widget, void *visual);
    void (*gtk_widget_set_app_paintable)(void *widget, gboolean app_paintable);
    GType (*gtk_window_get_type)(void);
    GType (*gtk_popover_get_type)(void);
    GType (*gtk_menu_get_type)(void);
    void *(*gtk_widget_path_new)(void);
    void (*gtk_widget_path_free)(void *path);
    gint (*gtk_widget_path_append_type)(void *path, GType type);
    void (*gtk_widget_path_iter_set_object_name)(void *path, gint pos, const char *name);
    void (*gtk_widget_path_iter_add_class)(void *path, gint pos, const char *name);
    void *(*gtk_style_context_new)(void);
    void (*gtk_style_context_set_screen)(void *context, void *screen);
    void (*gtk_style_context_set_path)(void *context, void *path);
    void (*gtk_style_context_get)(void *context, int state, ...);

    /* libxfce4panel-2.0 */
    GType (*xfce_panel_plugin_get_type)(void);
    void *(*xfce_panel_create_toggle_button)(void);
    void (*xfce_panel_plugin_add_action_widget)(void *plugin, void *widget);
    gint (*xfce_panel_plugin_get_icon_size)(void *plugin);
    gint (*xfce_panel_plugin_get_orientation)(void *plugin);
    void (*xfce_panel_plugin_menu_show_about)(void *plugin);
    void (*xfce_panel_plugin_menu_show_configure)(void *plugin);
    void (*xfce_panel_plugin_popup_window)(void *plugin, void *window, void *grab_widget);

    /* libxfconf */
    gboolean (*xfconf_init)(void **error);
    void *(*xfconf_channel_new)(const char *channel_name);
    gboolean (*xfconf_channel_get_bool)(void *channel, const char *property, gboolean default_value);
    gboolean (*xfconf_channel_set_bool)(void *channel, const char *property, gboolean value);

    /* libsqlite3 (optional; NULL if unavailable) */
    int (*sqlite3_open_v2)(const char *filename, void **ppDb, int flags, const char *zVfs);
    int (*sqlite3_close)(void *db);
    int (*sqlite3_busy_timeout)(void *db, int ms);
    int (*sqlite3_prepare_v2)(void *db, const char *zSql, int nByte, void **ppStmt, const char **pzTail);
    int (*sqlite3_step)(void *stmt);
    int (*sqlite3_finalize)(void *stmt);
    int (*sqlite3_bind_text)(void *stmt, int idx, const char *val, int n, void (*destructor)(void *));
    const unsigned char *(*sqlite3_column_text)(void *stmt, int iCol);
    int64_t (*sqlite3_column_int64)(void *stmt, int iCol);
    int (*sqlite3_column_int)(void *stmt, int iCol);
    int (*sqlite3_exec)(void *db, const char *sql, void *cb, void *arg, char **errmsg);
} PanelApi;

int panel_api_init(PanelApi *api);

#endif
