/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <gtk/gtk.h>

#include "capture/capture_backend.h"
#include "capture/xfce_x11_backend.h"

typedef struct {
  GtkApplication *application;
  GtkWidget *overlay;
  GtkWidget *status;
  GtkWidget *timer;
  GtkWidget *editor;
  GtkWidget *editor_image;
  GtkWidget *cursor_check;
  GtkWidget *border_check;
  AurelCaptureBackend *backend;
  AurelCaptureMode mode;
  guint delay_seconds;
  GdkPixbuf *image;
} AppState;

static const gchar *settings_path (void);
static void center_overlay_top (AppState *state);

static void
save_preferences (AppState *state)
{
  GKeyFile *keyfile = g_key_file_new ();
  gchar *contents;
  gchar *directory;

  g_key_file_set_integer (keyfile, "Capture", "last-mode", state->mode);
  g_key_file_set_integer (keyfile, "Capture", "delay-seconds",
                          state->delay_seconds);
  g_key_file_set_boolean (keyfile, "Capture", "include-cursor",
                          gtk_toggle_button_get_active (
                              GTK_TOGGLE_BUTTON (state->cursor_check)));
  g_key_file_set_boolean (keyfile, "Capture", "include-window-border",
                          gtk_toggle_button_get_active (
                              GTK_TOGGLE_BUTTON (state->border_check)));
  contents = g_key_file_to_data (keyfile, NULL, NULL);
  directory = g_path_get_dirname (settings_path ());
  g_mkdir_with_parents (directory, 0700);
  g_file_set_contents (settings_path (), contents, -1, NULL);
  g_free (directory);
  g_free (contents);
  g_key_file_unref (keyfile);
}

static void
load_preferences (AppState *state)
{
  GKeyFile *keyfile = g_key_file_new ();
  GError *error = NULL;

  state->mode = AUREL_CAPTURE_REGION;
  if (g_key_file_load_from_file (keyfile, settings_path (),
                                 G_KEY_FILE_NONE, &error)) {
    gint mode = g_key_file_get_integer (keyfile, "Capture", "last-mode", NULL);
    gint delay = g_key_file_get_integer (keyfile, "Capture", "delay-seconds", NULL);
    if (mode >= AUREL_CAPTURE_SCREEN && mode <= AUREL_CAPTURE_REGION)
      state->mode = (AurelCaptureMode) mode;
    if (delay == 0 || delay == 3 || delay == 5 || delay == 10)
      state->delay_seconds = delay;
  }
  g_clear_error (&error);
  g_key_file_unref (keyfile);
}

static const gchar *
settings_path (void)
{
  static gchar *path;
  if (path == NULL)
    path = g_build_filename (g_get_user_config_dir (), "aurel-screenshot",
                             "settings.ini", NULL);
  return path;
}

static void
copy_image_to_clipboard (AppState *state)
{
  GtkClipboard *clipboard = gtk_clipboard_get (GDK_SELECTION_CLIPBOARD);
  gtk_clipboard_set_image (clipboard, state->image);
  gtk_clipboard_store (clipboard);
}

static void
save_image (GtkButton *button, gpointer user_data)
{
  AppState *state = user_data;
  GtkWidget *dialog;

  (void) button;
  dialog = gtk_file_chooser_dialog_new (
      "Save Screenshot", GTK_WINDOW (state->editor),
      GTK_FILE_CHOOSER_ACTION_SAVE, "_Cancel", GTK_RESPONSE_CANCEL,
      "_Save", GTK_RESPONSE_ACCEPT, NULL);
  gtk_file_chooser_set_do_overwrite_confirmation (GTK_FILE_CHOOSER (dialog), TRUE);
  gtk_file_chooser_set_current_name (GTK_FILE_CHOOSER (dialog), "Screenshot.png");
  if (gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_ACCEPT) {
    gchar *filename = gtk_file_chooser_get_filename (GTK_FILE_CHOOSER (dialog));
    GError *error = NULL;
    if (!gdk_pixbuf_save (state->image, filename, "png", &error, NULL)) {
      GtkWidget *message = gtk_message_dialog_new (
          GTK_WINDOW (state->editor), GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR,
          GTK_BUTTONS_CLOSE, "Could not save screenshot: %s", error->message);
      gtk_dialog_run (GTK_DIALOG (message));
      gtk_widget_destroy (message);
      g_clear_error (&error);
    }
    g_free (filename);
  }
  gtk_widget_destroy (dialog);
}

static void
editor_closed (GtkWidget *widget, gpointer user_data)
{
  AppState *state = user_data;
  (void) widget;
  state->editor = NULL;
  g_application_quit (G_APPLICATION (state->application));
}

static void
open_editor (AppState *state)
{
  GtkWidget *window = gtk_application_window_new (state->application);
  GtkWidget *outer = gtk_box_new (GTK_ORIENTATION_VERTICAL, 8);
  GtkWidget *scroller = gtk_scrolled_window_new (NULL, NULL);
  GtkWidget *actions = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *copy = gtk_button_new_with_label ("Copy");
  GtkWidget *save = gtk_button_new_with_label ("Save");
  GtkWidget *done = gtk_button_new_with_label ("Close");

  state->editor = window;
  gtk_window_set_title (GTK_WINDOW (window), "Screenshot Editor");
  gtk_window_set_default_size (GTK_WINDOW (window), 900, 650);
  gtk_container_set_border_width (GTK_CONTAINER (outer), 10);
  gtk_container_add (GTK_CONTAINER (window), outer);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroller),
                                  GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
  gtk_box_pack_start (GTK_BOX (outer), scroller, TRUE, TRUE, 0);
  state->editor_image = gtk_image_new_from_pixbuf (state->image);
  gtk_container_add (GTK_CONTAINER (scroller), state->editor_image);
  gtk_box_pack_end (GTK_BOX (outer), actions, FALSE, FALSE, 0);
  gtk_box_pack_end (GTK_BOX (actions), done, FALSE, FALSE, 0);
  gtk_box_pack_end (GTK_BOX (actions), save, FALSE, FALSE, 0);
  gtk_box_pack_end (GTK_BOX (actions), copy, FALSE, FALSE, 0);

  g_signal_connect_swapped (copy, "clicked",
                            G_CALLBACK (copy_image_to_clipboard), state);
  g_signal_connect (save, "clicked", G_CALLBACK (save_image), state);
  g_signal_connect_swapped (done, "clicked",
                            G_CALLBACK (gtk_window_close), window);
  g_signal_connect (window, "destroy", G_CALLBACK (editor_closed), state);
  gtk_widget_show_all (window);
}

static void
set_status (AppState *state, const gchar *text)
{
  gboolean has_text = text != NULL && *text != '\0';

  gtk_label_set_text (GTK_LABEL (state->status), has_text ? text : "");
  gtk_widget_set_visible (state->status, has_text);
}

static void
capture_complete (GObject *source,
                  GAsyncResult *async_result,
                  gpointer user_data)
{
  AppState *state = user_data;
  AurelCaptureResult *result;
  GError *error = NULL;

  result = aurel_capture_backend_capture_finish (
      AUREL_CAPTURE_BACKEND (source), async_result, &error);
  if (result == NULL) {
    gtk_widget_show (state->overlay);
    center_overlay_top (state);
    set_status (state, error != NULL ? error->message : "Capture failed");
    g_clear_error (&error);
    return;
  }

  set_status (state, NULL);
  g_set_object (&state->image, result->image);
  aurel_capture_result_free (result);
  copy_image_to_clipboard (state);
  open_editor (state);
}

static void
start_capture (GtkButton *button, gpointer user_data)
{
  AppState *state = user_data;
  AurelCaptureRequest request = { 0 };
  AurelCaptureMode mode = state->mode;

  (void) button;

  if (!aurel_capture_backend_supports (state->backend, mode)) {
    set_status (state, "This capture mode is unavailable on this display");
    return;
  }

  state->mode = mode;
  save_preferences (state);
  request.mode = mode;
  request.delay_seconds = state->delay_seconds;
  request.include_cursor = gtk_toggle_button_get_active (
      GTK_TOGGLE_BUTTON (state->cursor_check));
  request.include_window_border = gtk_toggle_button_get_active (
      GTK_TOGGLE_BUTTON (state->border_check));

  set_status (state, "Capturing…");
  gtk_widget_hide (state->overlay);
  gdk_display_sync (gtk_widget_get_display (state->overlay));
  aurel_capture_backend_capture_async (state->backend, &request, NULL,
                                       capture_complete, state);
}

static GtkWidget *
make_mode_button (const gchar *label,
                  const gchar *icon_name,
                  const gchar *tooltip,
                  AurelCaptureMode mode,
                  GtkWidget *group_member)
{
  GtkWidget *button;
  GtkWidget *image;
  button = group_member == NULL
             ? gtk_radio_button_new (NULL)
             : gtk_radio_button_new_from_widget (GTK_RADIO_BUTTON (group_member));
  gtk_toggle_button_set_mode (GTK_TOGGLE_BUTTON (button), FALSE);
  image = gtk_image_new_from_icon_name (icon_name, GTK_ICON_SIZE_BUTTON);
  gtk_button_set_image (GTK_BUTTON (button), image);
  gtk_button_set_always_show_image (GTK_BUTTON (button), TRUE);
  atk_object_set_name (gtk_widget_get_accessible (button), label);
  g_object_set_data (G_OBJECT (button), "capture-mode",
                     GINT_TO_POINTER (mode));
  gtk_widget_set_tooltip_text (button, tooltip);
  return button;
}

static void
timer_changed (GtkComboBox *combo, gpointer user_data)
{
  AppState *state = user_data;
  gint active = gtk_combo_box_get_active (combo);
  static const guint delays[] = { 0, 3, 5, 10 };
  if (active < 0 || active >= (gint) G_N_ELEMENTS (delays))
    return;
  state->delay_seconds = delays[active];
  save_preferences (state);
}

static void
setting_toggled (GtkToggleButton *button, gpointer user_data)
{
  save_preferences (user_data);
  (void) button;
}

static gboolean
overlay_key_press (GtkWidget *widget, GdkEventKey *event, gpointer user_data)
{
  (void) widget;
  if (event->keyval == GDK_KEY_Escape) {
    g_application_quit (G_APPLICATION (((AppState *) user_data)->application));
    return TRUE;
  }
  return FALSE;
}

static GtkWidget *
make_settings_popover (AppState *state, GtkWidget *relative_to)
{
  GtkWidget *popover = gtk_popover_new (relative_to);
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_container_set_border_width (GTK_CONTAINER (box), 10);
  state->cursor_check = gtk_check_button_new_with_label ("Include cursor");
  state->border_check = gtk_check_button_new_with_label ("Window border");
  gtk_box_pack_start (GTK_BOX (box), state->cursor_check, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (box), state->border_check, FALSE, FALSE, 0);
  gtk_container_add (GTK_CONTAINER (popover), box);
  g_signal_connect (state->cursor_check, "toggled",
                    G_CALLBACK (setting_toggled), state);
  g_signal_connect (state->border_check, "toggled",
                    G_CALLBACK (setting_toggled), state);
  return popover;
}

static gboolean
clear_overlay_background (GtkWidget *widget, cairo_t *cr, gpointer user_data)
{
  (void) widget;
  (void) user_data;
  cairo_save (cr);
  cairo_set_operator (cr, CAIRO_OPERATOR_SOURCE);
  cairo_set_source_rgba (cr, 0, 0, 0, 0);
  cairo_paint (cr);
  cairo_restore (cr);
  return FALSE;
}

static void
center_overlay_top (AppState *state)
{
  GdkDisplay *display;
  GdkMonitor *monitor;
  GdkRectangle geometry;
  gint window_width;
  gint window_height;

  if (state->overlay == NULL)
    return;

  display = gtk_widget_get_display (state->overlay);
  monitor = gdk_display_get_primary_monitor (display);
  if (monitor == NULL && gdk_display_get_n_monitors (display) > 0)
    monitor = gdk_display_get_monitor (display, 0);
  if (monitor == NULL)
    return;

  gdk_monitor_get_geometry (monitor, &geometry);
  gtk_window_get_size (GTK_WINDOW (state->overlay),
                       &window_width, &window_height);
  if (window_width <= 1) {
    GtkRequisition natural_size;
    gtk_widget_get_preferred_size (state->overlay, NULL, &natural_size);
    window_width = natural_size.width;
  }
  gtk_window_move (GTK_WINDOW (state->overlay),
                   geometry.x + (geometry.width - window_width) / 2,
                   geometry.y + 24);
  (void) window_height;
}

static void
install_overlay_style (void)
{
  static const gchar css[] =
      ".capture-overlay {"
      "  background-color: @theme_bg_color;"
      "  border: 1px solid alpha(@theme_fg_color, 0.18);"
      "  border-radius: 14px;"
      "  padding: 8px;"
      "}"
      ".capture-overlay button {"
      "  border-radius: 7px;"
      "  padding: 6px 12px;"
      "  min-height: 32px;"
      "  font-size: 90%;"
      "}"
      ".capture-overlay button.capture-primary {"
      "  color: @theme_selected_fg_color;"
      "  background-color: @theme_selected_bg_color;"
      "  border-color: @theme_selected_bg_color;"
      "  padding-left: 12px; padding-right: 12px;"
      "  font-size: 110%;"
      "}";
  GtkCssProvider *provider = gtk_css_provider_new ();
  gtk_css_provider_load_from_data (provider, css, -1, NULL);
  gtk_style_context_add_provider_for_screen (
      gdk_screen_get_default (), GTK_STYLE_PROVIDER (provider),
      GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref (provider);
}

static void
remember_mode (GtkToggleButton *button, gpointer user_data)
{
  AppState *state = user_data;
  if (!gtk_toggle_button_get_active (button))
    return;
  state->mode = GPOINTER_TO_INT (
      g_object_get_data (G_OBJECT (button), "capture-mode"));
  save_preferences (state);
}

static void
activate (GtkApplication *application, gpointer user_data)
{
  AppState *state = user_data;
  GtkWidget *window;
  GtkWidget *toolbar;
  GtkWidget *timer_row;
  GtkWidget *timer_label;
  GtkWidget *settings_button;
  GtkWidget *cancel_button;
  GtkWidget *screen_button;
  GtkWidget *window_button;
  GtkWidget *region_button;
  GtkWidget *capture_button;
  GtkWidget *toolbar_frame;
  GtkWidget *left_spacer;
  GtkWidget *right_spacer;
  GtkWidget *popover;
  GtkWidget *root;
  GtkWidget *capture_image;
  GtkWidget *capture_label;
  GtkWidget *capture_content;
  GKeyFile *keyfile;
  gint timer_index = 0;

  if (state->editor != NULL) {
    gtk_window_present (GTK_WINDOW (state->editor));
    return;
  }
  if (state->overlay != NULL) {
    gtk_window_present (GTK_WINDOW (state->overlay));
    return;
  }

  load_preferences (state);
  install_overlay_style ();
  window = gtk_application_window_new (application);
  gtk_window_set_title (GTK_WINDOW (window), "Aurel Screenshot");
  gtk_window_set_default_size (GTK_WINDOW (window), 1, 1);
  gtk_window_set_decorated (GTK_WINDOW (window), FALSE);
  gtk_window_set_resizable (GTK_WINDOW (window), FALSE);
  gtk_window_set_keep_above (GTK_WINDOW (window), TRUE);
  gtk_window_set_skip_taskbar_hint (GTK_WINDOW (window), TRUE);
  gtk_window_set_skip_pager_hint (GTK_WINDOW (window), TRUE);
  gtk_window_set_type_hint (GTK_WINDOW (window), GDK_WINDOW_TYPE_HINT_TOOLBAR);
  gtk_widget_set_app_paintable (window, TRUE);
  GdkVisual *rgba_visual = gdk_screen_get_rgba_visual (
      gtk_widget_get_screen (window));
  if (rgba_visual != NULL)
    gtk_widget_set_visual (window, rgba_visual);
  g_signal_connect (window, "draw",
                    G_CALLBACK (clear_overlay_background), NULL);

  root = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_style_context_add_class (gtk_widget_get_style_context (root),
                               "capture-overlay");
  gtk_container_add (GTK_CONTAINER (window), root);

  toolbar_frame = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
  toolbar = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  left_spacer = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
  right_spacer = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_widget_set_hexpand (left_spacer, TRUE);
  gtk_widget_set_hexpand (right_spacer, TRUE);
  gtk_box_pack_start (GTK_BOX (toolbar_frame), left_spacer, TRUE, TRUE, 0);
  gtk_box_pack_start (GTK_BOX (toolbar_frame), toolbar, FALSE, FALSE, 0);
  gtk_box_pack_end (GTK_BOX (toolbar_frame), right_spacer, TRUE, TRUE, 0);
  gtk_box_pack_start (GTK_BOX (root), toolbar_frame, FALSE, TRUE, 0);

  capture_button = gtk_button_new ();
  capture_image = gtk_image_new_from_icon_name ("camera-photo-symbolic",
                                                GTK_ICON_SIZE_BUTTON);
  capture_label = gtk_label_new ("Capture");
  capture_content = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_box_pack_start (GTK_BOX (capture_content), capture_image, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (capture_content), capture_label, FALSE, FALSE, 0);
  gtk_widget_set_halign (capture_content, GTK_ALIGN_CENTER);
  gtk_container_add (GTK_CONTAINER (capture_button), capture_content);
  gtk_widget_set_tooltip_text (capture_button, "Capture using selected mode");
  atk_object_set_name (gtk_widget_get_accessible (capture_button),
                       "Capture screenshot");
  gtk_style_context_add_class (
      gtk_widget_get_style_context (capture_button), "capture-primary");
  gtk_box_pack_start (GTK_BOX (toolbar), capture_button, FALSE, FALSE, 0);

  region_button = make_mode_button ("Rectangle", "draw-rectangle",
                                    "Select rectangle mode",
                                    AUREL_CAPTURE_REGION, NULL);
  window_button = make_mode_button ("Window", "window-new-symbolic",
                                    "Select window mode",
                                    AUREL_CAPTURE_ACTIVE_WINDOW, region_button);
  screen_button = make_mode_button ("Full Screen", "video-display-symbolic",
                                    "Select full screen mode",
                                    AUREL_CAPTURE_SCREEN, region_button);
  gtk_box_pack_start (GTK_BOX (toolbar), region_button, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (toolbar), window_button, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (toolbar), screen_button, FALSE, FALSE, 0);
  g_signal_connect (region_button, "toggled", G_CALLBACK (remember_mode), state);
  g_signal_connect (window_button, "toggled", G_CALLBACK (remember_mode), state);
  g_signal_connect (screen_button, "toggled", G_CALLBACK (remember_mode), state);
  g_signal_connect (capture_button, "clicked", G_CALLBACK (start_capture), state);

  timer_row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 5);
  gtk_box_pack_start (GTK_BOX (toolbar), timer_row, FALSE, FALSE, 0);
  timer_label = gtk_label_new ("Delay");
  gtk_box_pack_start (GTK_BOX (timer_row), timer_label, FALSE, FALSE, 0);
  state->timer = gtk_combo_box_text_new ();
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (state->timer), "None");
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (state->timer), "3s");
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (state->timer), "5s");
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (state->timer), "10s");
  gtk_box_pack_start (GTK_BOX (timer_row), state->timer, FALSE, FALSE, 0);
  g_signal_connect (state->timer, "changed", G_CALLBACK (timer_changed), state);

  settings_button = gtk_menu_button_new ();
  gtk_button_set_image (GTK_BUTTON (settings_button),
      gtk_image_new_from_icon_name ("preferences-system-symbolic",
                                   GTK_ICON_SIZE_BUTTON));
  gtk_button_set_always_show_image (GTK_BUTTON (settings_button), TRUE);
  atk_object_set_name (gtk_widget_get_accessible (settings_button),
                       "Capture settings");
  gtk_widget_set_tooltip_text (settings_button, "Capture settings");
  gtk_box_pack_start (GTK_BOX (toolbar), settings_button, FALSE, FALSE, 0);
  cancel_button = gtk_button_new_from_icon_name ("window-close-symbolic",
                                                  GTK_ICON_SIZE_BUTTON);
  gtk_widget_set_tooltip_text (cancel_button, "Close Aurel Screenshot");
  atk_object_set_name (gtk_widget_get_accessible (cancel_button),
                       "Close Aurel Screenshot");
  gtk_box_pack_start (GTK_BOX (toolbar), cancel_button, FALSE, FALSE, 0);
  g_signal_connect_swapped (cancel_button, "clicked",
                            G_CALLBACK (g_application_quit), application);
  state->status = gtk_label_new ("");
  gtk_widget_set_no_show_all (state->status, TRUE);
  gtk_widget_set_margin_top (state->status, 4);
  gtk_widget_set_halign (state->status, GTK_ALIGN_START);
  g_signal_connect (window, "key-press-event",
                    G_CALLBACK (overlay_key_press), state);

  popover = make_settings_popover (state, settings_button);
  gtk_menu_button_set_popover (GTK_MENU_BUTTON (settings_button), popover);

  gtk_box_pack_start (GTK_BOX (root), state->status, FALSE, FALSE, 0);

  keyfile = g_key_file_new ();
  if (g_key_file_load_from_file (keyfile, settings_path (), G_KEY_FILE_NONE, NULL)) {
    gboolean include_cursor = g_key_file_get_boolean (keyfile, "Capture",
                                                      "include-cursor", NULL);
    gboolean include_border = g_key_file_get_boolean (keyfile, "Capture",
                                                      "include-window-border", NULL);
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (state->cursor_check), include_cursor);
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (state->border_check), include_border);
  }
  g_key_file_unref (keyfile);

  if (state->delay_seconds == 3)
    timer_index = 1;
  else if (state->delay_seconds == 5)
    timer_index = 2;
  else if (state->delay_seconds == 10)
    timer_index = 3;
  gtk_combo_box_set_active (GTK_COMBO_BOX (state->timer), timer_index);

  if (state->mode == AUREL_CAPTURE_ACTIVE_WINDOW)
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (window_button), TRUE);
  else if (state->mode == AUREL_CAPTURE_SCREEN)
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (screen_button), TRUE);
  else
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (region_button), TRUE);

  if (!aurel_capture_backend_supports (state->backend, AUREL_CAPTURE_SCREEN)) {
    gtk_widget_set_sensitive (screen_button, FALSE);
    gtk_widget_set_sensitive (window_button, FALSE);
    gtk_widget_set_sensitive (region_button, FALSE);
    set_status (state, "X11 capture is unavailable on this display");
  }

  state->overlay = window;
  gtk_widget_show_all (window);
  gtk_window_present (GTK_WINDOW (window));
  center_overlay_top (state);
}

int
main (int argc, char **argv)
{
  GtkApplication *application;
  AppState state = { 0 };
  gint status;

  state.backend = aurel_x11_capture_backend_new ();
  application = gtk_application_new ("org.aurel.Screenshot",
                                     G_APPLICATION_DEFAULT_FLAGS);
  state.application = application;
  g_signal_connect (application, "activate", G_CALLBACK (activate), &state);
  status = g_application_run (G_APPLICATION (application), argc, argv);

  g_clear_object (&state.image);
  g_clear_object (&state.backend);
  g_clear_object (&application);
  return status;
}
