/* Plugin settings persistence (XfceRc) and configuration dialog. */
#include "settings.h"
#include <libxfce4ui/libxfce4ui.h>
#include <libxfce4util/libxfce4util.h>

#define SETTINGS_GROUP "Settings"

static StartupTabMode
startup_tab_from_string (const gchar *str)
{
  if (g_strcmp0 (str, "recent") == 0)
    return STARTUP_TAB_RECENT;
  if (g_strcmp0 (str, "all") == 0)
    return STARTUP_TAB_ALL;
  if (g_strcmp0 (str, "last") == 0)
    return STARTUP_TAB_LAST;
  return STARTUP_TAB_FAVORITES;
}

static const gchar *
startup_tab_to_string (StartupTabMode mode)
{
  switch (mode)
    {
    case STARTUP_TAB_RECENT: return "recent";
    case STARTUP_TAB_ALL:    return "all";
    case STARTUP_TAB_LAST:   return "last";
    case STARTUP_TAB_FAVORITES:
    default:                 return "favorites";
    }
}

static PanelIconMode
panel_icon_mode_from_string (const gchar *str)
{
  if (g_strcmp0 (str, "symbolic") == 0)
    return PANEL_ICON_SYMBOLIC;
  if (g_strcmp0 (str, "custom") == 0)
    return PANEL_ICON_CUSTOM;
  return PANEL_ICON_GRID;
}

static const gchar *
panel_icon_mode_to_string (PanelIconMode mode)
{
  switch (mode)
    {
    case PANEL_ICON_SYMBOLIC: return "symbolic";
    case PANEL_ICON_CUSTOM:   return "custom";
    case PANEL_ICON_GRID:
    default:                  return "grid";
    }
}

void
settings_set_defaults (MenuSettings *s)
{
  s->display_mode      = DISPLAY_MODE_LIST;
  s->grid_columns      = SM_DEFAULT_GRID_COLUMNS;
  s->group_by_category = SM_DEFAULT_GROUP_BY_CATEGORY;
  s->startup_tab       = STARTUP_TAB_FAVORITES;
  s->popup_width       = SM_DEFAULT_WIDTH;
  s->popup_height      = SM_DEFAULT_HEIGHT;
  s->icon_size         = SM_DEFAULT_ICON_SIZE;
  s->panel_icon_mode   = PANEL_ICON_GRID;
  s->panel_icon_path[0] = '\0';
}

void
settings_load (XfcePanelPlugin *plugin, MenuSettings *s)
{
  gchar *file;
  XfceRc *rc;

  settings_set_defaults (s);
  if (plugin == NULL)
    return;

  file = xfce_panel_plugin_save_location (plugin, FALSE);
  if (file == NULL)
    return;

  rc = xfce_rc_simple_open (file, TRUE);
  g_free (file);
  if (rc == NULL)
    return;

  if (xfce_rc_has_group (rc, SETTINGS_GROUP))
    {
      const gchar *mode_str;
      const gchar *tab_str;
      gint cols, w, h, icon;

      xfce_rc_set_group (rc, SETTINGS_GROUP);
      mode_str = xfce_rc_read_entry (rc, "display-mode", "list");
      if (g_strcmp0 (mode_str, "grid") == 0)
        s->display_mode = DISPLAY_MODE_GRID;
      else
        s->display_mode = DISPLAY_MODE_LIST;

      cols = xfce_rc_read_int_entry (rc, "grid-columns", SM_DEFAULT_GRID_COLUMNS);
      s->grid_columns = CLAMP (cols, SM_MIN_GRID_COLUMNS, SM_MAX_GRID_COLUMNS);

      s->group_by_category = xfce_rc_read_bool_entry (rc, "group-by-category",
                                                      SM_DEFAULT_GROUP_BY_CATEGORY);

      tab_str = xfce_rc_read_entry (rc, "startup-tab", "favorites");
      s->startup_tab = startup_tab_from_string (tab_str);

      w = xfce_rc_read_int_entry (rc, "popup-width", SM_DEFAULT_WIDTH);
      h = xfce_rc_read_int_entry (rc, "popup-height", SM_DEFAULT_HEIGHT);
      icon = xfce_rc_read_int_entry (rc, "icon-size", SM_DEFAULT_ICON_SIZE);

      s->popup_width  = CLAMP (w, SM_MIN_WIDTH, SM_MAX_WIDTH);
      s->popup_height = CLAMP (h, SM_MIN_HEIGHT, SM_MAX_HEIGHT);
      s->icon_size    = CLAMP (icon, SM_MIN_ICON_SIZE, SM_MAX_ICON_SIZE);

      s->panel_icon_mode = panel_icon_mode_from_string (xfce_rc_read_entry (rc, "panel-icon-mode", "grid"));
      g_strlcpy (s->panel_icon_path, xfce_rc_read_entry (rc, "panel-icon-path", ""),
                 sizeof s->panel_icon_path);
    }

  xfce_rc_close (rc);
}

void
settings_save (XfcePanelPlugin *plugin, const MenuSettings *s)
{
  gchar *file;
  XfceRc *rc;

  if (plugin == NULL || s == NULL)
    return;

  file = xfce_panel_plugin_save_location (plugin, TRUE);
  if (file == NULL)
    return;

  rc = xfce_rc_simple_open (file, FALSE);
  g_free (file);
  if (rc == NULL)
    return;

  xfce_rc_set_group (rc, SETTINGS_GROUP);
  xfce_rc_write_entry (rc, "display-mode",
                       s->display_mode == DISPLAY_MODE_GRID ? "grid" : "list");
  xfce_rc_write_int_entry (rc, "grid-columns",
                           CLAMP (s->grid_columns, SM_MIN_GRID_COLUMNS, SM_MAX_GRID_COLUMNS));
  xfce_rc_write_bool_entry (rc, "group-by-category", s->group_by_category);
  xfce_rc_write_entry (rc, "startup-tab", startup_tab_to_string (s->startup_tab));
  xfce_rc_write_int_entry (rc, "popup-width",
                           CLAMP (s->popup_width, SM_MIN_WIDTH, SM_MAX_WIDTH));
  xfce_rc_write_int_entry (rc, "popup-height",
                           CLAMP (s->popup_height, SM_MIN_HEIGHT, SM_MAX_HEIGHT));
  xfce_rc_write_int_entry (rc, "icon-size",
                           CLAMP (s->icon_size, SM_MIN_ICON_SIZE, SM_MAX_ICON_SIZE));
  xfce_rc_write_entry (rc, "panel-icon-mode", panel_icon_mode_to_string (s->panel_icon_mode));
  xfce_rc_write_entry (rc, "panel-icon-path", s->panel_icon_path);

  xfce_rc_flush (rc);
  xfce_rc_close (rc);
}

void
settings_load_last_tab (XfcePanelPlugin *plugin, gchar **view_out, gchar **category_out)
{
  gchar *file;
  XfceRc *rc;

  *view_out = NULL;
  *category_out = NULL;
  if (plugin == NULL)
    return;

  file = xfce_panel_plugin_save_location (plugin, FALSE);
  if (file == NULL)
    return;

  rc = xfce_rc_simple_open (file, TRUE);
  g_free (file);
  if (rc == NULL)
    return;

  if (xfce_rc_has_group (rc, SETTINGS_GROUP))
    {
      const gchar *v, *c;
      xfce_rc_set_group (rc, SETTINGS_GROUP);
      v = xfce_rc_read_entry (rc, "last-view", NULL);
      c = xfce_rc_read_entry (rc, "last-category", NULL);
      if (v != NULL && v[0] != '\0')
        *view_out = g_strdup (v);
      if (c != NULL && c[0] != '\0')
        *category_out = g_strdup (c);
    }

  xfce_rc_close (rc);
}

void
settings_save_last_tab (XfcePanelPlugin *plugin, const gchar *view_str, const gchar *category)
{
  gchar *file;
  XfceRc *rc;

  if (plugin == NULL)
    return;

  file = xfce_panel_plugin_save_location (plugin, TRUE);
  if (file == NULL)
    return;

  rc = xfce_rc_simple_open (file, FALSE);
  g_free (file);
  if (rc == NULL)
    return;

  xfce_rc_set_group (rc, SETTINGS_GROUP);
  xfce_rc_write_entry (rc, "last-view", view_str != NULL ? view_str : "favorites");
  xfce_rc_write_entry (rc, "last-category", category != NULL ? category : "");
  xfce_rc_flush (rc);
  xfce_rc_close (rc);
}

/* ---------- Configuration Dialog ---------- */

typedef struct {
  XfcePanelPlugin     *plugin;
  MenuSettings         settings;
  SettingsChangedFunc  on_changed;
  gpointer             user_data;

  GtkWidget *combo_mode;
  GtkWidget *lbl_columns;
  GtkWidget *combo_columns;
  GtkWidget *combo_startup_tab;
  GtkWidget *check_group;
  GtkWidget *spin_width;
  GtkWidget *spin_height;
  GtkWidget *spin_icon;
  GtkWidget *radio_grid;
  GtkWidget *radio_symbolic;
  GtkWidget *radio_custom;
  GtkWidget *chooser_icon;
  gboolean   updating;
} SettingsDialogData;

static void
update_columns_sensitivity (SettingsDialogData *d)
{
  gboolean is_grid = (d->settings.display_mode == DISPLAY_MODE_GRID);
  gtk_widget_set_sensitive (d->lbl_columns, is_grid);
  gtk_widget_set_sensitive (d->combo_columns, is_grid);
}

static void
notify_changed (SettingsDialogData *d)
{
  settings_save (d->plugin, &d->settings);
  if (d->on_changed != NULL)
    d->on_changed (&d->settings, d->user_data);
}

static void
on_mode_changed (GtkComboBox *combo, gpointer data)
{
  SettingsDialogData *d = data;
  if (d->updating)
    return;
  d->settings.display_mode = (gtk_combo_box_get_active (combo) == 1)
                             ? DISPLAY_MODE_GRID : DISPLAY_MODE_LIST;
  update_columns_sensitivity (d);
  notify_changed (d);
}

static void
on_columns_changed (GtkComboBox *combo, gpointer data)
{
  SettingsDialogData *d = data;
  gint idx;
  if (d->updating)
    return;
  idx = gtk_combo_box_get_active (combo);
  d->settings.grid_columns = CLAMP (idx + SM_MIN_GRID_COLUMNS,
                                    SM_MIN_GRID_COLUMNS, SM_MAX_GRID_COLUMNS);
  notify_changed (d);
}

static void
on_startup_tab_changed (GtkComboBox *combo, gpointer data)
{
  SettingsDialogData *d = data;
  gint idx;
  if (d->updating)
    return;
  idx = gtk_combo_box_get_active (combo);
  d->settings.startup_tab = (StartupTabMode) CLAMP (idx, STARTUP_TAB_FAVORITES, STARTUP_TAB_LAST);
  notify_changed (d);
}

static void
on_group_toggled (GtkToggleButton *btn, gpointer data)
{
  SettingsDialogData *d = data;
  if (d->updating)
    return;
  d->settings.group_by_category = gtk_toggle_button_get_active (btn);
  notify_changed (d);
}

static void
on_width_changed (GtkSpinButton *spin, gpointer data)
{
  SettingsDialogData *d = data;
  if (d->updating)
    return;
  d->settings.popup_width = gtk_spin_button_get_value_as_int (spin);
  notify_changed (d);
}

static void
on_height_changed (GtkSpinButton *spin, gpointer data)
{
  SettingsDialogData *d = data;
  if (d->updating)
    return;
  d->settings.popup_height = gtk_spin_button_get_value_as_int (spin);
  notify_changed (d);
}

static void
on_icon_size_changed (GtkSpinButton *spin, gpointer data)
{
  SettingsDialogData *d = data;
  if (d->updating)
    return;
  d->settings.icon_size = gtk_spin_button_get_value_as_int (spin);
  notify_changed (d);
}

static void
update_icon_chooser_sensitivity (SettingsDialogData *d)
{
  gtk_widget_set_sensitive (d->chooser_icon, d->settings.panel_icon_mode == PANEL_ICON_CUSTOM);
}

static void
on_panel_icon_mode_toggled (GtkToggleButton *btn, gpointer data)
{
  SettingsDialogData *d = data;
  if (d->updating || !gtk_toggle_button_get_active (btn))
    return;
  if (GTK_WIDGET (btn) == d->radio_symbolic)
    d->settings.panel_icon_mode = PANEL_ICON_SYMBOLIC;
  else if (GTK_WIDGET (btn) == d->radio_custom)
    d->settings.panel_icon_mode = PANEL_ICON_CUSTOM;
  else
    d->settings.panel_icon_mode = PANEL_ICON_GRID;
  update_icon_chooser_sensitivity (d);
  notify_changed (d);
}

static void
on_panel_icon_file_set (GtkFileChooser *chooser, gpointer data)
{
  SettingsDialogData *d = data;
  gchar *path;
  if (d->updating)
    return;
  path = gtk_file_chooser_get_filename (chooser);
  if (path == NULL)
    return;
  g_strlcpy (d->settings.panel_icon_path, path, sizeof d->settings.panel_icon_path);
  g_free (path);
  d->settings.panel_icon_mode = PANEL_ICON_CUSTOM;
  notify_changed (d);
}

static void
sync_widgets (SettingsDialogData *d)
{
  d->updating = TRUE;
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (
    d->settings.panel_icon_mode == PANEL_ICON_SYMBOLIC ? d->radio_symbolic :
    d->settings.panel_icon_mode == PANEL_ICON_CUSTOM   ? d->radio_custom : d->radio_grid), TRUE);
  if (d->settings.panel_icon_path[0] != '\0')
    gtk_file_chooser_set_filename (GTK_FILE_CHOOSER (d->chooser_icon), d->settings.panel_icon_path);
  else
    gtk_file_chooser_unselect_all (GTK_FILE_CHOOSER (d->chooser_icon));
  update_icon_chooser_sensitivity (d);
  gtk_combo_box_set_active (GTK_COMBO_BOX (d->combo_mode),
                            d->settings.display_mode == DISPLAY_MODE_GRID ? 1 : 0);
  gtk_combo_box_set_active (GTK_COMBO_BOX (d->combo_columns),
                            CLAMP (d->settings.grid_columns, SM_MIN_GRID_COLUMNS, SM_MAX_GRID_COLUMNS) - SM_MIN_GRID_COLUMNS);
  gtk_combo_box_set_active (GTK_COMBO_BOX (d->combo_startup_tab),
                            CLAMP ((gint) d->settings.startup_tab, STARTUP_TAB_FAVORITES, STARTUP_TAB_LAST));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (d->check_group),
                                d->settings.group_by_category);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (d->spin_width), d->settings.popup_width);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (d->spin_height), d->settings.popup_height);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (d->spin_icon), d->settings.icon_size);
  update_columns_sensitivity (d);
  d->updating = FALSE;
}

static void
on_dialog_response (GtkDialog *dialog, gint response, gpointer data)
{
  SettingsDialogData *d = data;

  if (response == GTK_RESPONSE_REJECT)
    {
      settings_set_defaults (&d->settings);
      sync_widgets (d);
      notify_changed (d);
      return;
    }

  gtk_widget_destroy (GTK_WIDGET (dialog));
}

static void
on_dialog_destroy (GtkWidget *dialog, gpointer data)
{
  SettingsDialogData *d = data;
  (void) dialog;
  if (d->plugin != NULL)
    xfce_panel_plugin_unblock_menu (d->plugin);
  g_free (d);
}

static GtkWidget *
add_row_label (GtkGrid *grid, gint row, const gchar *text)
{
  GtkWidget *lbl = gtk_label_new_with_mnemonic (text);
  gtk_label_set_xalign (GTK_LABEL (lbl), 0.0f);
  gtk_widget_set_hexpand (lbl, TRUE);
  gtk_grid_attach (grid, lbl, 0, row, 1, 1);
  return lbl;
}

GtkWidget *
settings_dialog_show (XfcePanelPlugin     *plugin,
                      const MenuSettings  *current,
                      SettingsChangedFunc  on_changed,
                      gpointer             user_data)
{
  SettingsDialogData *d = g_new0 (SettingsDialogData, 1);
  GtkWidget *dialog, *content, *grid, *lbl;

  d->plugin     = plugin;
  d->settings   = *current;
  d->on_changed = on_changed;
  d->user_data  = user_data;

  if (plugin != NULL)
    xfce_panel_plugin_block_menu (plugin);

  dialog = xfce_titled_dialog_new_with_mixed_buttons (
    "Start Menu Settings",
    plugin != NULL ? GTK_WINDOW (gtk_widget_get_toplevel (GTK_WIDGET (plugin))) : NULL,
    GTK_DIALOG_DESTROY_WITH_PARENT,
    "document-revert", "_Defaults", GTK_RESPONSE_REJECT,
    "window-close-symbolic", "_Close", GTK_RESPONSE_CLOSE,
    NULL);
  gtk_window_set_position (GTK_WINDOW (dialog), GTK_WIN_POS_CENTER);
  gtk_window_set_icon_name (GTK_WINDOW (dialog), "start-here");
  gtk_window_set_resizable (GTK_WINDOW (dialog), FALSE);

  content = gtk_dialog_get_content_area (GTK_DIALOG (dialog));
  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), 12);
  gtk_grid_set_column_spacing (GTK_GRID (grid), 18);
  gtk_container_set_border_width (GTK_CONTAINER (grid), 16);
  gtk_box_pack_start (GTK_BOX (content), grid, TRUE, TRUE, 0);

  /* Display mode */
  lbl = add_row_label (GTK_GRID (grid), 0, "_Display mode:");
  d->combo_mode = gtk_combo_box_text_new ();
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (d->combo_mode), "List View");
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (d->combo_mode), "Grid View");
  gtk_label_set_mnemonic_widget (GTK_LABEL (lbl), d->combo_mode);
  gtk_grid_attach (GTK_GRID (grid), d->combo_mode, 1, 0, 1, 1);

  /* Grid columns */
  d->lbl_columns = add_row_label (GTK_GRID (grid), 1, "_Grid columns:");
  d->combo_columns = gtk_combo_box_text_new ();
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (d->combo_columns), "2 Columns");
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (d->combo_columns), "3 Columns");
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (d->combo_columns), "4 Columns");
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (d->combo_columns), "5 Columns");
  gtk_label_set_mnemonic_widget (GTK_LABEL (d->lbl_columns), d->combo_columns);
  gtk_grid_attach (GTK_GRID (grid), d->combo_columns, 1, 1, 1, 1);

  /* Default startup tab */
  lbl = add_row_label (GTK_GRID (grid), 2, "Default _startup tab:");
  d->combo_startup_tab = gtk_combo_box_text_new ();
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (d->combo_startup_tab), "Favorites");
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (d->combo_startup_tab), "Recent");
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (d->combo_startup_tab), "All Applications");
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (d->combo_startup_tab), "Last Open Tab");
  gtk_label_set_mnemonic_widget (GTK_LABEL (lbl), d->combo_startup_tab);
  gtk_grid_attach (GTK_GRID (grid), d->combo_startup_tab, 1, 2, 1, 1);

  /* Group applications by category */
  d->check_group = gtk_check_button_new_with_mnemonic ("_Group applications by category");
  gtk_grid_attach (GTK_GRID (grid), d->check_group, 0, 3, 2, 1);

  /* Popup width */
  lbl = add_row_label (GTK_GRID (grid), 4, "Popup _width (px):");
  d->spin_width = gtk_spin_button_new_with_range (SM_MIN_WIDTH, SM_MAX_WIDTH, 10);
  gtk_spin_button_set_digits (GTK_SPIN_BUTTON (d->spin_width), 0);
  gtk_label_set_mnemonic_widget (GTK_LABEL (lbl), d->spin_width);
  gtk_grid_attach (GTK_GRID (grid), d->spin_width, 1, 4, 1, 1);

  /* Popup height */
  lbl = add_row_label (GTK_GRID (grid), 5, "Popup _height (px):");
  d->spin_height = gtk_spin_button_new_with_range (SM_MIN_HEIGHT, SM_MAX_HEIGHT, 10);
  gtk_spin_button_set_digits (GTK_SPIN_BUTTON (d->spin_height), 0);
  gtk_label_set_mnemonic_widget (GTK_LABEL (lbl), d->spin_height);
  gtk_grid_attach (GTK_GRID (grid), d->spin_height, 1, 5, 1, 1);

  /* Application icon size */
  lbl = add_row_label (GTK_GRID (grid), 6, "Application _icon size (px):");
  d->spin_icon = gtk_spin_button_new_with_range (SM_MIN_ICON_SIZE, SM_MAX_ICON_SIZE, 4);
  gtk_spin_button_set_digits (GTK_SPIN_BUTTON (d->spin_icon), 0);
  gtk_label_set_mnemonic_widget (GTK_LABEL (lbl), d->spin_icon);
  gtk_grid_attach (GTK_GRID (grid), d->spin_icon, 1, 6, 1, 1);

  /* Panel button icon */
  lbl = gtk_label_new (NULL);
  gtk_label_set_markup (GTK_LABEL (lbl), "<b>Panel button icon</b>");
  gtk_label_set_xalign (GTK_LABEL (lbl), 0.0f);
  gtk_grid_attach (GTK_GRID (grid), lbl, 0, 7, 2, 1);

  d->radio_grid = gtk_radio_button_new_with_mnemonic (NULL, "Default icon");
  d->radio_symbolic = gtk_radio_button_new_with_mnemonic_from_widget (
    GTK_RADIO_BUTTON (d->radio_grid), "System icon");
  d->radio_custom = gtk_radio_button_new_with_mnemonic_from_widget (
    GTK_RADIO_BUTTON (d->radio_grid), "_Custom icon:");
  gtk_grid_attach (GTK_GRID (grid), d->radio_grid, 0, 8, 2, 1);
  gtk_grid_attach (GTK_GRID (grid), d->radio_symbolic, 0, 9, 2, 1);
  gtk_grid_attach (GTK_GRID (grid), d->radio_custom, 0, 10, 1, 1);

  d->chooser_icon = gtk_file_chooser_button_new ("Choose Panel Icon", GTK_FILE_CHOOSER_ACTION_OPEN);
  {
    GtkFileFilter *filter = gtk_file_filter_new ();
    gtk_file_filter_set_name (filter, "Images");
    gtk_file_filter_add_pixbuf_formats (filter);
    gtk_file_filter_add_mime_type (filter, "image/svg+xml");
    gtk_file_chooser_add_filter (GTK_FILE_CHOOSER (d->chooser_icon), filter);
  }
  gtk_grid_attach (GTK_GRID (grid), d->chooser_icon, 1, 10, 1, 1);

  sync_widgets (d);

  g_signal_connect (d->radio_grid, "toggled", G_CALLBACK (on_panel_icon_mode_toggled), d);
  g_signal_connect (d->radio_symbolic, "toggled", G_CALLBACK (on_panel_icon_mode_toggled), d);
  g_signal_connect (d->radio_custom, "toggled", G_CALLBACK (on_panel_icon_mode_toggled), d);
  g_signal_connect (d->chooser_icon, "file-set", G_CALLBACK (on_panel_icon_file_set), d);
  g_signal_connect (d->combo_mode, "changed", G_CALLBACK (on_mode_changed), d);
  g_signal_connect (d->combo_columns, "changed", G_CALLBACK (on_columns_changed), d);
  g_signal_connect (d->combo_startup_tab, "changed", G_CALLBACK (on_startup_tab_changed), d);
  g_signal_connect (d->check_group, "toggled", G_CALLBACK (on_group_toggled), d);
  g_signal_connect (d->spin_width, "value-changed", G_CALLBACK (on_width_changed), d);
  g_signal_connect (d->spin_height, "value-changed", G_CALLBACK (on_height_changed), d);
  g_signal_connect (d->spin_icon, "value-changed", G_CALLBACK (on_icon_size_changed), d);
  g_signal_connect (dialog, "response", G_CALLBACK (on_dialog_response), d);
  g_signal_connect (dialog, "destroy", G_CALLBACK (on_dialog_destroy), d);

  gtk_widget_show_all (dialog);
  return dialog;
}
