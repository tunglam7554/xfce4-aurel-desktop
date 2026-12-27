/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <gtk/gtk.h>

#include "capture/capture_backend.h"
#include "capture/xfce_x11_backend.h"
#include "editor/editor.h"
#include "services/capture-feedback.h"
#include "services/clipboard-service.h"

typedef struct {
  GtkApplication *application;
  GtkWidget *overlay;
  GtkWidget *status;
  GtkWidget *timer;
  GtkWidget *editor;
  GtkWidget *cursor_check;
  GtkWidget *border_check;
  GtkWidget *auto_open_editor_check;
  GtkWidget *overlay_revealer;
  GtkWidget *settings_revealer;
  AurelCaptureBackend *backend;
  AurelCaptureMode mode;
  guint delay_seconds;
  GdkPixbuf *image;
  AurelCaptureRequest pending_request;
  gulong overlay_after_paint_id;
  guint clipboard_store_id;
  gboolean capture_pending;
  gboolean capture_after_reveal;
  gboolean quit_after_reveal;
  gboolean new_capture_requested;
  gboolean editor_launch_requested;
} AppState;

static const gchar *settings_path (void);
static void center_overlay_top (AppState *state);
static gboolean resize_overlay_to_content (gpointer user_data);
static void activate (GtkApplication *application, gpointer user_data);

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
  g_key_file_set_boolean (keyfile, "Capture", "open-editor-after-capture",
                          gtk_toggle_button_get_active (
                              GTK_TOGGLE_BUTTON (state->auto_open_editor_check)));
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

/* The overlay is only hidden, with its revealer collapsed, after a capture.
 * Presenting the window alone would leave it invisible. */
static void
show_overlay (AppState *state)
{
  gtk_widget_show (state->overlay);
  gtk_window_present (GTK_WINDOW (state->overlay));
  gtk_revealer_set_transition_duration (
      GTK_REVEALER (state->overlay_revealer), 180);
  gtk_revealer_set_reveal_child (GTK_REVEALER (state->overlay_revealer), TRUE);
  center_overlay_top (state);
}

static void
editor_new_screenshot (gpointer user_data)
{
  AppState *state = user_data;
  state->new_capture_requested = TRUE;
}

static void
editor_closed (GtkWidget *widget, gpointer user_data)
{
  AppState *state = user_data;
  (void) widget;
  state->editor = NULL;

  if (state->new_capture_requested) {
    state->new_capture_requested = FALSE;
    state->editor_launch_requested = FALSE;
    if (state->overlay != NULL) {
      show_overlay (state);
    } else {
      activate (state->application, state);
    }
    return;
  }

  g_application_quit (G_APPLICATION (state->application));
}

static void
open_editor (AppState *state)
{
  if (state->image == NULL)
    return;
  if (state->editor != NULL) {
    gtk_window_present (GTK_WINDOW (state->editor));
    return;
  }

  state->editor = aurel_editor_open (state->application, state->image,
                                     editor_new_screenshot, state);
  if (state->editor != NULL)
    g_signal_connect (state->editor, "destroy",
                      G_CALLBACK (editor_closed), state);
}

static void
show_capture_notification (AppState *state)
{
  GNotification *notification = g_notification_new ("Screenshot captured");

  g_notification_set_body (notification, "Click to open the screenshot editor.");
  g_notification_set_default_action (notification, "app.open-editor");
  g_application_send_notification (G_APPLICATION (state->application),
                                   "screenshot-captured", notification);
  g_object_unref (notification);
}

static void
open_editor_from_notification (GSimpleAction *action,
                              GVariant *parameter,
                              gpointer user_data)
{
  AppState *state = user_data;

  (void) action;
  (void) parameter;
  g_application_withdraw_notification (G_APPLICATION (state->application),
                                       "screenshot-captured");
  open_editor (state);
}

static void
set_status (AppState *state, const gchar *text)
{
  gboolean has_text = text != NULL && *text != '\0';

  gtk_label_set_text (GTK_LABEL (state->status), has_text ? text : "");
  gtk_widget_set_visible (state->status, has_text);
}

static gboolean
store_clipboard_idle (gpointer user_data)
{
  AppState *state = user_data;
  GdkDisplay *display = NULL;

  state->clipboard_store_id = 0;
  if (state->overlay != NULL)
    display = gtk_widget_get_display (state->overlay);
  else if (state->editor != NULL)
    display = gtk_widget_get_display (state->editor);
  else
    display = gdk_display_get_default ();

  if (display != NULL)
    aurel_clipboard_store_image (display);

  return G_SOURCE_REMOVE;
}

static void
schedule_clipboard_store (AppState *state)
{
  if (state->clipboard_store_id != 0)
    g_source_remove (state->clipboard_store_id);
  state->clipboard_store_id = g_idle_add_full (
      G_PRIORITY_LOW, store_clipboard_idle, state, NULL);
}

static void
capture_complete (GObject *source,
                  GAsyncResult *async_result,
                  gpointer user_data)
{
  AppState *state = user_data;
  AurelCaptureResult *result;
  GError *error = NULL;
  GdkDisplay *display;

  result = aurel_capture_backend_capture_finish (
      AUREL_CAPTURE_BACKEND (source), async_result, &error);
  state->capture_pending = FALSE;
  if (result == NULL) {
    gtk_widget_show (state->overlay);
    center_overlay_top (state);
    set_status (state, error != NULL ? error->message : "Capture failed");
    gtk_revealer_set_transition_duration (
        GTK_REVEALER (state->overlay_revealer), 180);
    gtk_revealer_set_reveal_child (GTK_REVEALER (state->overlay_revealer), TRUE);
    g_clear_error (&error);
    return;
  }

  set_status (state, NULL);
  g_set_object (&state->image, result->image);
  aurel_capture_result_free (result);
  aurel_capture_feedback_play (gtk_widget_get_display (state->overlay));

  if (gtk_toggle_button_get_active (
          GTK_TOGGLE_BUTTON (state->auto_open_editor_check)))
    open_editor (state);
  else
    show_capture_notification (state);

  display = gtk_widget_get_display (state->overlay);
  aurel_clipboard_set_image (display, state->image);
  schedule_clipboard_store (state);
}

static gboolean
begin_capture_after_overlay_hide (gpointer user_data)
{
  AppState *state = user_data;

  gdk_display_sync (gtk_widget_get_display (state->overlay));
  aurel_capture_backend_capture_async (state->backend,
                                       &state->pending_request, NULL,
                                       capture_complete, state);
  return G_SOURCE_REMOVE;
}

static void
finish_overlay_exit (AppState *state)
{
  if (state->capture_after_reveal) {
    state->capture_after_reveal = FALSE;
    gtk_widget_hide (state->overlay);
    gdk_display_sync (gtk_widget_get_display (state->overlay));
    g_timeout_add (200, begin_capture_after_overlay_hide, state);
  } else if (state->quit_after_reveal) {
    state->quit_after_reveal = FALSE;
    g_application_quit (G_APPLICATION (state->application));
  }
}

static void
overlay_after_paint (GdkFrameClock *frame_clock, gpointer user_data)
{
  AppState *state = user_data;

  if (state->overlay_after_paint_id != 0) {
    g_signal_handler_disconnect (frame_clock, state->overlay_after_paint_id);
    state->overlay_after_paint_id = 0;
  }
  finish_overlay_exit (state);
}

static void
overlay_reveal_finished (GObject *object,
                         GParamSpec *pspec,
                         gpointer user_data)
{
  AppState *state = user_data;
  GtkRevealer *revealer = GTK_REVEALER (object);
  GdkFrameClock *frame_clock;

  (void) pspec;
  if (gtk_revealer_get_child_revealed (revealer)) {
    g_idle_add (resize_overlay_to_content, state);
    return;
  }

  if (gtk_revealer_get_reveal_child (revealer))
    return;

  if (state->overlay_after_paint_id != 0)
    return;
  frame_clock = gtk_widget_get_frame_clock (state->overlay);
  if (frame_clock == NULL) {
    finish_overlay_exit (state);
    return;
  }
  state->overlay_after_paint_id = g_signal_connect_after (
      frame_clock, "after-paint", G_CALLBACK (overlay_after_paint), state);
}

static void
dismiss_overlay (AppState *state)
{
  if (state->capture_pending || state->quit_after_reveal)
    return;
  state->quit_after_reveal = TRUE;
  state->capture_after_reveal = FALSE;
  gtk_revealer_set_transition_duration (
      GTK_REVEALER (state->overlay_revealer), 350);
  gtk_revealer_set_reveal_child (GTK_REVEALER (state->overlay_revealer), FALSE);
}

static void
close_overlay (GtkButton *button, gpointer user_data)
{
  (void) button;
  dismiss_overlay (user_data);
}

static void
start_capture (GtkButton *button, gpointer user_data)
{
  AppState *state = user_data;
  AurelCaptureMode mode = state->mode;

  (void) button;

  if (state->capture_pending || state->quit_after_reveal)
    return;
  if (!aurel_capture_backend_supports (state->backend, mode)) {
    set_status (state, "This capture mode is unavailable on this display");
    return;
  }

  state->mode = mode;
  save_preferences (state);
  state->pending_request.mode = mode;
  state->pending_request.delay_seconds = state->delay_seconds;
  state->pending_request.include_cursor = gtk_toggle_button_get_active (
      GTK_TOGGLE_BUTTON (state->cursor_check));
  state->pending_request.include_window_border = gtk_toggle_button_get_active (
      GTK_TOGGLE_BUTTON (state->border_check));

  set_status (state, "Capturing…");
  state->capture_pending = TRUE;
  state->capture_after_reveal = TRUE;
  state->quit_after_reveal = FALSE;
  gtk_revealer_set_transition_duration (
      GTK_REVEALER (state->overlay_revealer), 350);
  gtk_revealer_set_reveal_child (GTK_REVEALER (state->overlay_revealer), FALSE);
}

static gboolean
draw_rectangle_corner_icon (GtkWidget *widget, cairo_t *cr, gpointer user_data)
{
  GtkStyleContext *context;
  GdkRGBA color;
  GtkAllocation allocation;
  const gdouble inset = 2.5;
  const gdouble corner = 4.0;
  gdouble right;
  gdouble bottom;
  (void) user_data;

  gtk_widget_get_allocation (widget, &allocation);
  right = allocation.width - inset;
  bottom = allocation.height - inset;
  context = gtk_widget_get_style_context (widget);
  gtk_style_context_get_color (context, gtk_widget_get_state_flags (widget),
                               &color);
  gdk_cairo_set_source_rgba (cr, &color);
  cairo_set_line_width (cr, 1.5);
  cairo_set_line_cap (cr, CAIRO_LINE_CAP_SQUARE);
  cairo_move_to (cr, inset, inset + corner);
  cairo_line_to (cr, inset, inset);
  cairo_line_to (cr, inset + corner, inset);
  cairo_move_to (cr, right - corner, inset);
  cairo_line_to (cr, right, inset);
  cairo_line_to (cr, right, inset + corner);
  cairo_move_to (cr, right, bottom - corner);
  cairo_line_to (cr, right, bottom);
  cairo_line_to (cr, right - corner, bottom);
  cairo_move_to (cr, inset + corner, bottom);
  cairo_line_to (cr, inset, bottom);
  cairo_line_to (cr, inset, bottom - corner);
  cairo_stroke (cr);
  return FALSE;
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
  if (g_strcmp0 (icon_name, "aurel-rectangle-selection") == 0) {
    image = gtk_drawing_area_new ();
    gtk_widget_set_size_request (image, 16, 16);
    g_signal_connect (image, "draw",
                      G_CALLBACK (draw_rectangle_corner_icon), NULL);
  } else {
    image = gtk_image_new_from_icon_name (icon_name, GTK_ICON_SIZE_BUTTON);
  }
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
    dismiss_overlay (user_data);
    return TRUE;
  }
  return FALSE;
}

static GtkWidget *
make_settings_panel (AppState *state)
{
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_container_set_border_width (GTK_CONTAINER (box), 8);
  state->cursor_check = gtk_check_button_new_with_label ("Include cursor");
  state->border_check = gtk_check_button_new_with_label ("Window border");
  state->auto_open_editor_check = gtk_check_button_new_with_label (
      "Open editor after capture");
  gtk_box_pack_start (GTK_BOX (box), state->cursor_check, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (box), state->border_check, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (box), state->auto_open_editor_check,
                      FALSE, FALSE, 0);
  g_signal_connect (state->cursor_check, "toggled",
                    G_CALLBACK (setting_toggled), state);
  g_signal_connect (state->border_check, "toggled",
                    G_CALLBACK (setting_toggled), state);
  g_signal_connect (state->auto_open_editor_check, "toggled",
                    G_CALLBACK (setting_toggled), state);
  return box;
}

static void
toggle_settings_panel (GtkToggleButton *button, gpointer user_data)
{
  AppState *state = user_data;
  gboolean expanded = gtk_toggle_button_get_active (button);

  gtk_revealer_set_reveal_child (GTK_REVEALER (state->settings_revealer),
                                 expanded);
  g_idle_add (resize_overlay_to_content, state);
  gtk_widget_set_tooltip_text (GTK_WIDGET (button),
                               expanded ? "Hide capture settings"
                                        : "Show capture settings");
  atk_object_set_name (gtk_widget_get_accessible (GTK_WIDGET (button)),
                       expanded ? "Hide capture settings"
                                : "Show capture settings");
}

static void
overlay_size_allocated (GtkWidget *widget,
                        GtkAllocation *allocation,
                        gpointer user_data)
{
  (void) widget;
  (void) allocation;
  center_overlay_top (user_data);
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

static gboolean
resize_overlay_to_content (gpointer user_data)
{
  AppState *state = user_data;
  GtkRequisition natural_size;

  gtk_widget_get_preferred_size (state->overlay, NULL, &natural_size);
  gtk_window_resize (GTK_WINDOW (state->overlay),
                     natural_size.width, natural_size.height);
  center_overlay_top (state);
  return G_SOURCE_REMOVE;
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
  GtkWidget *settings_panel;
  GtkWidget *toolbar_frame;
  GtkWidget *left_spacer;
  GtkWidget *right_spacer;
  GtkWidget *root;
  GtkWidget *capture_image;
  GtkWidget *capture_label;
  GtkWidget *capture_content;
  GKeyFile *keyfile;
  gint timer_index = 0;

  if (state->editor_launch_requested)
    return;

  if (state->editor != NULL) {
    gtk_window_present (GTK_WINDOW (state->editor));
    return;
  }
  if (state->overlay != NULL) {
    if (state->editor != NULL)
      gtk_window_present (GTK_WINDOW (state->editor));
    else if (!state->capture_pending && !state->quit_after_reveal)
      show_overlay (state);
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
  state->overlay_revealer = gtk_revealer_new ();
  gtk_revealer_set_transition_type (GTK_REVEALER (state->overlay_revealer),
                                    GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
  gtk_revealer_set_transition_duration (GTK_REVEALER (state->overlay_revealer),
                                        180);
  gtk_revealer_set_reveal_child (GTK_REVEALER (state->overlay_revealer), FALSE);
  gtk_container_add (GTK_CONTAINER (state->overlay_revealer), root);
  gtk_container_add (GTK_CONTAINER (window), state->overlay_revealer);
  g_signal_connect (state->overlay_revealer, "notify::child-revealed",
                    G_CALLBACK (overlay_reveal_finished), state);

  toolbar_frame = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
  toolbar = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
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

  region_button = make_mode_button ("Rectangle", "aurel-rectangle-selection",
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

  settings_button = gtk_toggle_button_new ();
  gtk_toggle_button_set_mode (GTK_TOGGLE_BUTTON (settings_button), FALSE);
  gtk_button_set_image (GTK_BUTTON (settings_button),
      gtk_image_new_from_icon_name ("preferences-system-symbolic",
                                   GTK_ICON_SIZE_BUTTON));
  gtk_button_set_always_show_image (GTK_BUTTON (settings_button), TRUE);
  atk_object_set_name (gtk_widget_get_accessible (settings_button),
                       "Capture settings");
  gtk_widget_set_tooltip_text (settings_button, "Show capture settings");
  gtk_box_pack_start (GTK_BOX (toolbar), settings_button, FALSE, FALSE, 0);
  g_signal_connect (settings_button, "toggled",
                    G_CALLBACK (toggle_settings_panel), state);
  cancel_button = gtk_button_new_from_icon_name ("window-close-symbolic",
                                                  GTK_ICON_SIZE_BUTTON);
  gtk_widget_set_tooltip_text (cancel_button, "Close Aurel Screenshot");
  atk_object_set_name (gtk_widget_get_accessible (cancel_button),
                       "Close Aurel Screenshot");
  gtk_box_pack_start (GTK_BOX (toolbar), cancel_button, FALSE, FALSE, 0);
  g_signal_connect (cancel_button, "clicked",
                    G_CALLBACK (close_overlay), state);
  state->status = gtk_label_new ("");
  gtk_widget_set_no_show_all (state->status, TRUE);
  gtk_widget_set_margin_top (state->status, 4);
  gtk_widget_set_halign (state->status, GTK_ALIGN_START);
  g_signal_connect (window, "key-press-event",
                    G_CALLBACK (overlay_key_press), state);

  state->settings_revealer = gtk_revealer_new ();
  gtk_revealer_set_transition_type (GTK_REVEALER (state->settings_revealer),
                                   GTK_REVEALER_TRANSITION_TYPE_NONE);
  settings_panel = make_settings_panel (state);
  gtk_container_add (GTK_CONTAINER (state->settings_revealer), settings_panel);
  gtk_box_pack_start (GTK_BOX (root), state->settings_revealer,
                      FALSE, TRUE, 0);
  gtk_revealer_set_reveal_child (GTK_REVEALER (state->settings_revealer),
                                 FALSE);

  gtk_box_pack_start (GTK_BOX (root), state->status, FALSE, FALSE, 0);

  keyfile = g_key_file_new ();
  if (g_key_file_load_from_file (keyfile, settings_path (), G_KEY_FILE_NONE, NULL)) {
    gboolean include_cursor = g_key_file_get_boolean (keyfile, "Capture",
                                                      "include-cursor", NULL);
    gboolean include_border = g_key_file_get_boolean (keyfile, "Capture",
                                                      "include-window-border", NULL);
    gboolean open_editor_after_capture = g_key_file_get_boolean (
        keyfile, "Capture", "open-editor-after-capture", NULL);
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (state->cursor_check), include_cursor);
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (state->border_check), include_border);
    gtk_toggle_button_set_active (
        GTK_TOGGLE_BUTTON (state->auto_open_editor_check),
        open_editor_after_capture);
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
  gtk_revealer_set_reveal_child (GTK_REVEALER (state->overlay_revealer), TRUE);
  center_overlay_top (state);
  g_signal_connect (window, "size-allocate",
                    G_CALLBACK (overlay_size_allocated), state);
}

/* Use the system's screenshot icon for every window, trying the usual
 * names in order so it works across icon themes. */
static void
setup_app_icon (void)
{
  static const gchar *const names[] = {
    "applets-screenshooter", "xfce4-screenshooter", "org.gnome.Screenshot",
    "gnome-screenshot", "accessories-screenshot", "camera-photo", NULL
  };
  GtkIconTheme *theme = gtk_icon_theme_get_default ();
  guint i;

  for (i = 0; names[i] != NULL; i++) {
    if (gtk_icon_theme_has_icon (theme, names[i])) {
      gtk_window_set_default_icon_name (names[i]);
      return;
    }
  }
}

static gint
handle_command_line (GApplication *application,
                     GApplicationCommandLine *command_line,
                     gpointer user_data)
{
  AppState *state = user_data;
  GVariantDict *options = g_application_command_line_get_options_dict (command_line);
  GVariant *editor_option = g_variant_dict_lookup_value (options, "editor", NULL);
  const gchar *filename = NULL;
  GError *error = NULL;
  GdkPixbuf *image;

  setup_app_icon ();
  if (editor_option == NULL) {
    g_application_activate (application);
    return 0;
  }
  if (g_variant_is_of_type (editor_option, G_VARIANT_TYPE_STRING))
    filename = g_variant_get_string (editor_option, NULL);
  else if (g_variant_is_of_type (editor_option, G_VARIANT_TYPE_BYTESTRING))
    filename = g_variant_get_bytestring (editor_option);
  if (filename == NULL) {
    g_variant_unref (editor_option);
    g_application_command_line_printerr (command_line,
                                         "Invalid --editor image path.\n");
    return 1;
  }

  state->editor_launch_requested = TRUE;

  if (state->editor != NULL) {
    gtk_window_present (GTK_WINDOW (state->editor));
    g_variant_unref (editor_option);
    return 0;
  }

  image = gdk_pixbuf_new_from_file (filename, &error);
  if (image == NULL) {
    g_application_command_line_printerr (
        command_line, "Could not open image for editing: %s\n",
        error != NULL ? error->message : "Unknown error");
    g_clear_error (&error);
    state->editor_launch_requested = FALSE;
    g_variant_unref (editor_option);
    return 1;
  }
  g_variant_unref (editor_option);

  /* A command-line activation may arrive while the overlay is open. Destroy
   * it before creating the editor so it cannot remain visible in front. */
  if (state->overlay != NULL) {
    gtk_widget_destroy (state->overlay);
    state->overlay = NULL;
  }

  g_set_object (&state->image, image);
  g_object_unref (image);
  state->editor = aurel_editor_open (GTK_APPLICATION (application),
                                     state->image,
                                     editor_new_screenshot, state);
  if (state->editor != NULL)
    g_signal_connect (state->editor, "destroy",
                      G_CALLBACK (editor_closed), state);
  return state->editor != NULL ? 0 : 1;
}

int
main (int argc, char **argv)
{
  GtkApplication *application;
  GSimpleAction *open_editor_action;
  AppState state = { 0 };
  gint status;
  const GOptionEntry options[] = {
    { "editor", 0, 0, G_OPTION_ARG_FILENAME, NULL,
      "Open an image directly in the screenshot editor", "IMAGE" },
    { NULL }
  };

  state.backend = aurel_x11_capture_backend_new ();
  application = gtk_application_new ("org.aurel.Screenshot",
                                     G_APPLICATION_HANDLES_COMMAND_LINE);
  state.application = application;
  g_application_add_main_option_entries (G_APPLICATION (application), options);
  g_signal_connect (application, "command-line",
                    G_CALLBACK (handle_command_line), &state);
  open_editor_action = g_simple_action_new ("open-editor", NULL);
  g_signal_connect (open_editor_action, "activate",
                    G_CALLBACK (open_editor_from_notification), &state);
  g_action_map_add_action (G_ACTION_MAP (application),
                           G_ACTION (open_editor_action));
  g_object_unref (open_editor_action);
  g_signal_connect (application, "activate", G_CALLBACK (activate), &state);
  status = g_application_run (G_APPLICATION (application), argc, argv);

  if (state.clipboard_store_id != 0)
    g_source_remove (state.clipboard_store_id);
  g_clear_object (&state.image);
  g_clear_object (&state.backend);
  g_clear_object (&application);
  return status;
}
