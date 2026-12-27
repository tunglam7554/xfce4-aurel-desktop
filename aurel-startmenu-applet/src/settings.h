#ifndef SM_SETTINGS_H
#define SM_SETTINGS_H

#include <gtk/gtk.h>
#include <libxfce4panel/libxfce4panel.h>

#define SM_DEFAULT_WIDTH   480
#define SM_MIN_WIDTH       320
#define SM_MAX_WIDTH       1600

#define SM_DEFAULT_HEIGHT  620
#define SM_MIN_HEIGHT      360
#define SM_MAX_HEIGHT      1200

#define SM_DEFAULT_ICON_SIZE 32
#define SM_MIN_ICON_SIZE     16
#define SM_MAX_ICON_SIZE     64

#define SM_DEFAULT_GRID_COLUMNS      4
#define SM_MIN_GRID_COLUMNS          2
#define SM_MAX_GRID_COLUMNS          5
#define SM_DEFAULT_GROUP_BY_CATEGORY TRUE

typedef enum {
  DISPLAY_MODE_LIST = 0,
  DISPLAY_MODE_GRID = 1
} MenuDisplayMode;

typedef enum {
  STARTUP_TAB_FAVORITES = 0,
  STARTUP_TAB_RECENT    = 1,
  STARTUP_TAB_ALL       = 2,
  STARTUP_TAB_LAST      = 3
} StartupTabMode;

typedef enum {
  PANEL_ICON_GRID     = 0,   /* bundled 3x3 dot grid (symbolic, default) */
  PANEL_ICON_SYMBOLIC = 1,   /* theme's start-here-symbolic */
  PANEL_ICON_CUSTOM   = 2    /* user-picked image file */
} PanelIconMode;

#define SM_PANEL_ICON_GRID_NAME "aurel-startmenu-symbolic"
#define SM_PANEL_ICON_PATH_MAX  1024

typedef struct {
  MenuDisplayMode display_mode;
  gint            grid_columns;
  gboolean        group_by_category;
  StartupTabMode  startup_tab;
  gint            popup_width;
  gint            popup_height;
  gint            icon_size;
  PanelIconMode   panel_icon_mode;
  gchar           panel_icon_path[SM_PANEL_ICON_PATH_MAX];
} MenuSettings;

typedef void (*SettingsChangedFunc) (const MenuSettings *settings, gpointer user_data);

void       settings_set_defaults (MenuSettings *s);
void       settings_load (XfcePanelPlugin *plugin, MenuSettings *s);
void       settings_save (XfcePanelPlugin *plugin, const MenuSettings *s);

void       settings_load_last_tab (XfcePanelPlugin *plugin, gchar **view_out, gchar **category_out);
void       settings_save_last_tab (XfcePanelPlugin *plugin, const gchar *view_str, const gchar *category);

/* Opens the plugin configuration dialog (blocks panel menu while open). */
GtkWidget *settings_dialog_show (XfcePanelPlugin     *plugin,
                                 const MenuSettings  *current,
                                 SettingsChangedFunc  on_changed,
                                 gpointer             user_data);

#endif
