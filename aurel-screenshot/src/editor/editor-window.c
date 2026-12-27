/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "editor.h"

#include <math.h>

#include "editor-canvas.h"
#include "editor-document.h"
#include "editor-export.h"
#include "annotations/annotation.h"
#include "../services/clipboard-service.h"

#define EDITOR_STATE_KEY "aurel-editor-window-state"
#define TOOL_BUTTON_COUNT 9

static const gchar *const swatch_colors[] = {
  "#ff3b30", "#ff9500", "#ffcc00", "#34c759",
  "#007aff", "#af52de", "#000000", "#ffffff"
};
static const gchar *const swatch_names[] = {
  "Red", "Orange", "Yellow", "Green", "Blue", "Purple", "Black", "White"
};

typedef enum {
  GLYPH_SELECT,
  GLYPH_PEN,
  GLYPH_HIGHLIGHTER,
  GLYPH_ERASER,
  GLYPH_RECTANGLE,
  GLYPH_ELLIPSE,
  GLYPH_LINE,
  GLYPH_ARROW,
  GLYPH_CROP
} ToolGlyph;

typedef struct {
  GtkWidget *window;
  GtkWidget *canvas;
  GtkWidget *zoom_label;
  GtkWidget *options_revealer;
  GtkWidget *crop_actions_revealer;
  GtkWidget *image_info;
  GtkWidget *tool_buttons[TOOL_BUTTON_COUNT];
  GtkWidget *swatches[G_N_ELEMENTS (swatch_colors)];
  GtkWidget *color_button;
  GtkWidget *width_scale;
  gboolean updating_swatches;
  gboolean dirty;
  gchar *filename;
  GtkWidget *undo_button;
  GtkWidget *redo_button;
  AurelEditorDocument *document;
  AurelEditorNewScreenshotFunc new_screenshot;
  gpointer user_data;
} EditorWindowState;

static void
history_changed (gboolean can_undo, gboolean can_redo, gboolean dirty,
                 gpointer user_data)
{
  EditorWindowState *state = user_data;
  state->dirty = dirty;
  if (state->undo_button != NULL)
    gtk_widget_set_sensitive (state->undo_button, can_undo);
  if (state->redo_button != NULL)
    gtk_widget_set_sensitive (state->redo_button, can_redo);
  if (state->image_info != NULL) {
    GdkPixbuf *image = aurel_editor_document_get_image (state->document);
    gchar *text = g_strdup_printf ("%d × %d px", gdk_pixbuf_get_width (image),
                                   gdk_pixbuf_get_height (image));
    gtk_label_set_text (GTK_LABEL (state->image_info), text);
    g_free (text);
  }
  if (state->window != NULL) {
    gchar *basename = state->filename != NULL
                        ? g_path_get_basename (state->filename) : NULL;
    gchar *title = basename != NULL
      ? g_strdup_printf ("%s%s — Screenshot Editor", basename,
                         dirty ? " *" : "")
      : g_strdup_printf ("Screenshot Editor%s", dirty ? " *" : "");
    gtk_window_set_title (GTK_WINDOW (state->window), title);
    g_free (title);
    g_free (basename);
  }
}

static void
undo_clicked (GtkButton *button, gpointer user_data)
{
  EditorWindowState *state = user_data;
  (void) button;
  aurel_editor_canvas_undo (state->canvas);
}

static void
redo_clicked (GtkButton *button, gpointer user_data)
{
  EditorWindowState *state = user_data;
  (void) button;
  aurel_editor_canvas_redo (state->canvas);
}

static void
tool_toggled (GtkToggleButton *button, gpointer user_data)
{
  EditorWindowState *state = user_data;
  gint tool = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (button), "editor-tool"));
  gint shape = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (button), "editor-shape"));
  guint i;
  if (!gtk_toggle_button_get_active (button))
    return;
  for (i = 0; i < G_N_ELEMENTS (state->tool_buttons); i++)
    if (state->tool_buttons[i] != GTK_WIDGET (button))
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (state->tool_buttons[i]), FALSE);
  if (shape > 0)
    aurel_editor_canvas_set_shape (state->canvas, (AurelAnnotationType) (shape - 1));
  aurel_editor_canvas_set_tool (state->canvas, (AurelEditorTool) tool);
  if (state->options_revealer != NULL)
    gtk_revealer_set_reveal_child (GTK_REVEALER (state->options_revealer),
                                   tool == AUREL_EDITOR_TOOL_PEN ||
                                   tool == AUREL_EDITOR_TOOL_HIGHLIGHTER ||
                                   tool == AUREL_EDITOR_TOOL_SHAPES);
  if (state->crop_actions_revealer != NULL)
    gtk_revealer_set_reveal_child (GTK_REVEALER (state->crop_actions_revealer),
                                   tool == AUREL_EDITOR_TOOL_CROP);
}

static void
finish_crop_ui (EditorWindowState *state)
{
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (state->tool_buttons[8]), FALSE);
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (state->tool_buttons[0]), TRUE);
}

static void
crop_apply_clicked (GtkButton *button, gpointer user_data)
{
  EditorWindowState *state = user_data;
  (void) button;
  if (aurel_editor_canvas_apply_crop (state->canvas))
    finish_crop_ui (state);
}

static void
crop_cancel_clicked (GtkButton *button, gpointer user_data)
{
  EditorWindowState *state = user_data;
  (void) button;
  aurel_editor_canvas_cancel_crop (state->canvas);
  finish_crop_ui (state);
}

static void
style_changed (GtkWidget *widget, gpointer user_data)
{
  EditorWindowState *state = user_data;
  GdkRGBA color;
  (void) widget;
  gtk_color_chooser_get_rgba (GTK_COLOR_CHOOSER (state->color_button), &color);
  aurel_editor_canvas_set_style (state->canvas, &color,
                                 gtk_range_get_value (GTK_RANGE (state->width_scale)));
}

static void
set_swatches_inactive (EditorWindowState *state, GtkWidget *except)
{
  guint i;
  state->updating_swatches = TRUE;
  for (i = 0; i < G_N_ELEMENTS (state->swatches); i++)
    if (state->swatches[i] != except)
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (state->swatches[i]), FALSE);
  state->updating_swatches = FALSE;
}

static void
swatch_toggled (GtkToggleButton *button, gpointer user_data)
{
  EditorWindowState *state = user_data;
  gint index = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (button), "swatch-index"));
  GdkRGBA color;

  if (state->updating_swatches)
    return;
  if (!gtk_toggle_button_get_active (button)) {
    /* A swatch stays selected when clicked again. */
    state->updating_swatches = TRUE;
    gtk_toggle_button_set_active (button, TRUE);
    state->updating_swatches = FALSE;
    return;
  }
  set_swatches_inactive (state, GTK_WIDGET (button));
  gdk_rgba_parse (&color, swatch_colors[index]);
  gtk_color_chooser_set_rgba (GTK_COLOR_CHOOSER (state->color_button), &color);
  style_changed (NULL, state);
}

static void
custom_color_set (GtkColorButton *button, gpointer user_data)
{
  EditorWindowState *state = user_data;
  (void) button;
  set_swatches_inactive (state, NULL);
  style_changed (NULL, state);
}

static gchar *
format_width (GtkScale *scale, gdouble value, gpointer user_data)
{
  (void) scale;
  (void) user_data;
  return g_strdup_printf ("%.0f px", value);
}

static GtkWidget *
make_swatch (EditorWindowState *state, guint index)
{
  GtkWidget *button = gtk_toggle_button_new ();
  GtkCssProvider *provider = gtk_css_provider_new ();
  gchar *css = g_strdup_printf (
      "button { background-image: none; background-color: %s;"
      "  min-width: 18px; min-height: 18px; padding: 0;"
      "  border-radius: 9999px; box-shadow: none;"
      "  border: 1px solid alpha(currentColor, 0.3); }"
      "button:checked { box-shadow: inset 0 0 0 2px rgba(255,255,255,0.85),"
      "  0 0 0 2px alpha(currentColor, 0.85); }",
      swatch_colors[index]);

  gtk_css_provider_load_from_data (provider, css, -1, NULL);
  gtk_style_context_add_provider (gtk_widget_get_style_context (button),
                                  GTK_STYLE_PROVIDER (provider),
                                  GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref (provider);
  g_free (css);
  gtk_widget_set_valign (button, GTK_ALIGN_CENTER);
  gtk_widget_set_tooltip_text (button, swatch_names[index]);
  atk_object_set_name (gtk_widget_get_accessible (button), swatch_names[index]);
  g_object_set_data (G_OBJECT (button), "swatch-index", GINT_TO_POINTER (index));
  g_signal_connect (button, "toggled", G_CALLBACK (swatch_toggled), state);
  state->swatches[index] = button;
  return button;
}

/* Tool glyphs are drawn with cairo so they match across icon themes
 * and follow the theme's foreground color. */
static gboolean
glyph_draw (GtkWidget *widget, cairo_t *cr, gpointer user_data)
{
  ToolGlyph glyph = (ToolGlyph) GPOINTER_TO_INT (user_data);
  GtkStyleContext *context = gtk_widget_get_style_context (widget);
  GdkRGBA color;

  gtk_style_context_get_color (context, gtk_widget_get_state_flags (widget), &color);
  cairo_translate (cr, (gtk_widget_get_allocated_width (widget) - 18) / 2.0,
                   (gtk_widget_get_allocated_height (widget) - 18) / 2.0);
  gdk_cairo_set_source_rgba (cr, &color);
  cairo_set_line_width (cr, 1.6);
  cairo_set_line_cap (cr, CAIRO_LINE_CAP_ROUND);
  cairo_set_line_join (cr, CAIRO_LINE_JOIN_ROUND);

  switch (glyph) {
  case GLYPH_SELECT:
    cairo_move_to (cr, 4.5, 2.5);
    cairo_line_to (cr, 4.5, 14.5);
    cairo_line_to (cr, 7.4, 11.6);
    cairo_line_to (cr, 9.6, 16.0);
    cairo_line_to (cr, 11.4, 15.1);
    cairo_line_to (cr, 9.3, 10.8);
    cairo_line_to (cr, 13.4, 10.6);
    cairo_close_path (cr);
    cairo_fill (cr);
    break;
  case GLYPH_PEN:
    cairo_save (cr);
    cairo_translate (cr, 9.0, 9.0);
    cairo_rotate (cr, -M_PI / 4.0);
    cairo_rectangle (cr, -7.0, -2.2, 10.0, 4.4);       /* barrel */
    cairo_stroke (cr);
    cairo_move_to (cr, 3.0, -2.2);                     /* tip */
    cairo_line_to (cr, 7.2, 0.0);
    cairo_line_to (cr, 3.0, 2.2);
    cairo_fill (cr);
    cairo_restore (cr);
    break;
  case GLYPH_HIGHLIGHTER:
    cairo_save (cr);
    cairo_translate (cr, 9.0, 8.0);
    cairo_rotate (cr, -M_PI / 4.0);
    cairo_rectangle (cr, -3.0, -6.5, 6.0, 8.5);        /* body */
    cairo_stroke (cr);
    cairo_move_to (cr, -3.0, 2.0);                     /* chisel tip */
    cairo_line_to (cr, -1.5, 5.0);
    cairo_line_to (cr, 1.5, 5.0);
    cairo_line_to (cr, 3.0, 2.0);
    cairo_fill (cr);
    cairo_restore (cr);
    cairo_set_line_width (cr, 2.6);                    /* ink stroke */
    cairo_set_source_rgba (cr, color.red, color.green, color.blue, color.alpha * 0.45);
    cairo_move_to (cr, 2.5, 16.0);
    cairo_line_to (cr, 15.5, 16.0);
    cairo_stroke (cr);
    break;
  case GLYPH_ERASER:
    cairo_save (cr);
    cairo_translate (cr, 9.0, 8.5);
    cairo_rotate (cr, -M_PI / 4.0);
    cairo_rectangle (cr, -6.0, -3.4, 12.0, 6.8);
    cairo_stroke (cr);
    cairo_rectangle (cr, -6.0, -3.4, 5.0, 6.8);
    cairo_fill (cr);
    cairo_restore (cr);
    cairo_move_to (cr, 8.0, 16.0);
    cairo_line_to (cr, 15.5, 16.0);
    cairo_stroke (cr);
    break;
  case GLYPH_RECTANGLE:
    cairo_rectangle (cr, 3.0, 4.0, 12.0, 10.0);
    cairo_stroke (cr);
    break;
  case GLYPH_ELLIPSE:
    cairo_save (cr);
    cairo_translate (cr, 9.0, 9.0);
    cairo_scale (cr, 1.0, 0.78);
    cairo_arc (cr, 0.0, 0.0, 6.5, 0.0, 2.0 * M_PI);
    cairo_restore (cr);
    cairo_stroke (cr);
    break;
  case GLYPH_LINE:
    cairo_move_to (cr, 3.5, 14.5);
    cairo_line_to (cr, 14.5, 3.5);
    cairo_stroke (cr);
    break;
  case GLYPH_ARROW:
    cairo_move_to (cr, 3.5, 14.5);
    cairo_line_to (cr, 14.5, 3.5);
    cairo_move_to (cr, 8.0, 3.5);
    cairo_line_to (cr, 14.5, 3.5);
    cairo_line_to (cr, 14.5, 10.0);
    cairo_stroke (cr);
    break;
  case GLYPH_CROP:
    cairo_move_to (cr, 7.0, 3.5); cairo_line_to (cr, 3.5, 3.5);
    cairo_line_to (cr, 3.5, 7.0);
    cairo_move_to (cr, 11.0, 3.5); cairo_line_to (cr, 14.5, 3.5);
    cairo_line_to (cr, 14.5, 7.0);
    cairo_move_to (cr, 3.5, 11.0); cairo_line_to (cr, 3.5, 14.5);
    cairo_line_to (cr, 7.0, 14.5);
    cairo_move_to (cr, 14.5, 11.0); cairo_line_to (cr, 14.5, 14.5);
    cairo_line_to (cr, 11.0, 14.5);
    cairo_stroke (cr);
    break;
  }
  return FALSE;
}

/* shape is an AurelAnnotationType, or -1 when the tool has none. */
static GtkWidget *
make_tool_button (EditorWindowState *state, GtkWidget *box,
                  guint index, ToolGlyph glyph, const gchar *tooltip,
                  AurelEditorTool tool, gint shape)
{
  GtkWidget *button = gtk_toggle_button_new ();
  GtkWidget *area = gtk_drawing_area_new ();
  gtk_widget_set_size_request (area, 18, 18);
  g_signal_connect (area, "draw", G_CALLBACK (glyph_draw), GINT_TO_POINTER (glyph));
  gtk_container_add (GTK_CONTAINER (button), area);
  gtk_widget_set_tooltip_text (button, tooltip);
  atk_object_set_name (gtk_widget_get_accessible (button), tooltip);
  g_object_set_data (G_OBJECT (button), "editor-tool", GINT_TO_POINTER (tool));
  g_object_set_data (G_OBJECT (button), "editor-shape", GINT_TO_POINTER (shape + 1));
  g_signal_connect (button, "toggled", G_CALLBACK (tool_toggled), state);
  state->tool_buttons[index] = button;
  gtk_box_pack_start (GTK_BOX (box), button, FALSE, FALSE, 0);
  return button;
}

static void
editor_window_state_free (gpointer user_data)
{
  EditorWindowState *state = user_data;
  aurel_editor_document_unref (state->document);
  g_free (state->filename);
  g_free (state);
}

static void
zoom_changed (gdouble zoom, gpointer user_data)
{
  EditorWindowState *state = user_data;
  gchar *text = g_strdup_printf ("%.0f%%", zoom * 100.0);
  gtk_button_set_label (GTK_BUTTON (state->zoom_label), text);
  g_free (text);
}

static void
viewport_size_allocated (GtkWidget *widget,
                         GtkAllocation *allocation,
                         gpointer user_data)
{
  EditorWindowState *state = user_data;
  (void) widget;
  aurel_editor_canvas_set_viewport (state->canvas,
                                    MAX (1, allocation->width - 16),
                                    MAX (1, allocation->height - 16));
}

static void
copy_clicked (GtkButton *button, gpointer user_data)
{
  EditorWindowState *state = user_data;
  GdkPixbuf *image = aurel_editor_canvas_render_image (state->canvas);
  (void) button;
  aurel_clipboard_copy_image (gtk_widget_get_display (state->window), image);
  g_object_unref (image);
}

static gboolean
save_current (EditorWindowState *state, gboolean force_dialog)
{
  GdkPixbuf *image = aurel_editor_canvas_render_image (state->canvas);
  gchar *saved_path = NULL;
  gboolean saved = aurel_editor_export_image (
      GTK_WINDOW (state->window), image, state->filename,
      force_dialog, &saved_path);
  g_object_unref (image);
  if (saved) {
    if (saved_path != NULL) {
      g_free (state->filename);
      state->filename = saved_path;
    }
    aurel_editor_canvas_mark_saved (state->canvas);
  }
  return saved;
}

static gboolean
confirm_discard_or_save (EditorWindowState *state)
{
  GtkWidget *dialog;
  gint response;
  if (!aurel_editor_canvas_is_dirty (state->canvas))
    return TRUE;
  dialog = gtk_message_dialog_new (
      GTK_WINDOW (state->window), GTK_DIALOG_MODAL,
      GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE,
      "Save changes to this screenshot before closing?");
  gtk_dialog_add_buttons (GTK_DIALOG (dialog),
                          "_Cancel", GTK_RESPONSE_CANCEL,
                          "_Discard", GTK_RESPONSE_REJECT,
                          "_Save", GTK_RESPONSE_ACCEPT, NULL);
  gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_ACCEPT);
  response = gtk_dialog_run (GTK_DIALOG (dialog));
  gtk_widget_destroy (dialog);
  if (response == GTK_RESPONSE_ACCEPT)
    return save_current (state, FALSE);
  return response == GTK_RESPONSE_REJECT;
}

static gboolean
editor_delete_event (GtkWidget *window, GdkEvent *event, gpointer user_data)
{
  (void) window;
  (void) event;
  return !confirm_discard_or_save (user_data);
}

static void
save_clicked (GtkButton *button, gpointer user_data)
{
  (void) button;
  save_current (user_data, FALSE);
}

static void
new_screenshot_clicked (GtkButton *button, gpointer user_data)
{
  EditorWindowState *state = user_data;
  (void) button;
  if (!confirm_discard_or_save (state))
    return;
  if (state->new_screenshot != NULL)
    state->new_screenshot (state->user_data);
  gtk_widget_destroy (state->window);
}

static void
zoom_clicked (GtkButton *button, gpointer user_data)
{
  EditorWindowState *state = user_data;
  const gchar *action = g_object_get_data (G_OBJECT (button), "zoom-action");

  if (g_strcmp0 (action, "in") == 0)
    aurel_editor_canvas_zoom_by (state->canvas, 1.2);
  else if (g_strcmp0 (action, "out") == 0)
    aurel_editor_canvas_zoom_by (state->canvas, 1.0 / 1.2);
  else if (g_strcmp0 (action, "actual") == 0)
    aurel_editor_canvas_set_zoom (state->canvas, 1.0);
  else if (g_strcmp0 (action, "fit") == 0)
    aurel_editor_canvas_fit (state->canvas);
}

static GtkWidget *
make_icon_button (const gchar *icon_name,
                  const gchar *tooltip,
                  const gchar *action,
                  GCallback callback,
                  gpointer user_data)
{
  GtkWidget *button = gtk_button_new_from_icon_name (icon_name,
                                                      GTK_ICON_SIZE_BUTTON);
  gtk_widget_set_tooltip_text (button, tooltip);
  atk_object_set_name (gtk_widget_get_accessible (button), tooltip);
  if (action != NULL)
    g_object_set_data (G_OBJECT (button), "zoom-action", (gpointer) action);
  if (callback != NULL)
    g_signal_connect (button, "clicked", callback, user_data);
  return button;
}

static gboolean
editor_key_press (GtkWidget *widget, GdkEventKey *event, gpointer user_data)
{
  EditorWindowState *state = user_data;
  GdkModifierType modifiers = event->state & gtk_accelerator_get_default_mod_mask ();
  gboolean control = (modifiers & GDK_CONTROL_MASK) != 0;

  (void) widget;
  if (control && (event->keyval == GDK_KEY_plus ||
                  event->keyval == GDK_KEY_KP_Add ||
                  event->keyval == GDK_KEY_equal)) {
    aurel_editor_canvas_zoom_by (state->canvas, 1.2);
    return TRUE;
  }
  if (control && (event->keyval == GDK_KEY_minus ||
                  event->keyval == GDK_KEY_KP_Subtract)) {
    aurel_editor_canvas_zoom_by (state->canvas, 1.0 / 1.2);
    return TRUE;
  }
  if (control && event->keyval == GDK_KEY_0) {
    aurel_editor_canvas_fit (state->canvas);
    return TRUE;
  }
  if (control && event->keyval == GDK_KEY_s) {
    save_current (state, (modifiers & GDK_SHIFT_MASK) != 0);
    return TRUE;
  }
  if (control && event->keyval == GDK_KEY_z) {
    if ((modifiers & GDK_SHIFT_MASK) != 0)
      aurel_editor_canvas_redo (state->canvas);
    else
      aurel_editor_canvas_undo (state->canvas);
    return TRUE;
  }
  if (control && event->keyval == GDK_KEY_y) {
    aurel_editor_canvas_redo (state->canvas);
    return TRUE;
  }
  if (control && event->keyval == GDK_KEY_c) {
    GdkPixbuf *image = aurel_editor_canvas_render_image (state->canvas);
    aurel_clipboard_copy_image (gtk_widget_get_display (state->window), image);
    g_object_unref (image);
    return TRUE;
  }
  if (control && event->keyval == GDK_KEY_n && state->new_screenshot != NULL) {
    if (!confirm_discard_or_save (state))
      return TRUE;
    state->new_screenshot (state->user_data);
    gtk_widget_destroy (state->window);
    return TRUE;
  }
  if (event->keyval == GDK_KEY_Delete || event->keyval == GDK_KEY_BackSpace) {
    aurel_editor_canvas_delete_selected (state->canvas);
    return TRUE;
  }
  return FALSE;
}

static void
add_class (GtkWidget *widget, const gchar *name)
{
  gtk_style_context_add_class (gtk_widget_get_style_context (widget), name);
}

static GtkWidget *
make_linked_box (void)
{
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
  add_class (box, "linked");
  return box;
}

GtkWidget *
aurel_editor_open (GtkApplication *application,
                   GdkPixbuf *screenshot,
                   AurelEditorNewScreenshotFunc new_screenshot,
                   gpointer user_data)
{
  EditorWindowState *state;
  GtkWidget *window;
  GtkWidget *outer;
  GtkWidget *header;
  GtkWidget *history_box;
  GtkWidget *tools;
  GtkWidget *shapes;
  GtkWidget *title_box;
  guint i;
  GtkWidget *new_button;
  GtkWidget *copy_button;
  GtkWidget *save_button;
  GtkWidget *options;
  GtkWidget *crop_actions;
  GtkWidget *crop_apply;
  GtkWidget *crop_cancel;
  GtkWidget *scroller;
  GtkWidget *statusbar;
  GtkWidget *image_info;
  GtkWidget *zoom_box;
  GtkWidget *zoom_out;
  GtkWidget *zoom_in;
  GtkWidget *fit;
  gchar *info_text;
  GdkPixbuf *image;

  g_return_val_if_fail (GTK_IS_APPLICATION (application), NULL);
  g_return_val_if_fail (GDK_IS_PIXBUF (screenshot), NULL);

  state = g_new0 (EditorWindowState, 1);
  state->document = aurel_editor_document_new (screenshot);
  state->new_screenshot = new_screenshot;
  state->user_data = user_data;

  window = gtk_application_window_new (application);
  state->window = window;
  g_object_set_data_full (G_OBJECT (window), EDITOR_STATE_KEY,
                          state, editor_window_state_free);
  gtk_window_set_title (GTK_WINDOW (window), "Screenshot Editor");
  gtk_window_set_default_size (GTK_WINDOW (window), 1000, 720);
  gtk_window_set_position (GTK_WINDOW (window), GTK_WIN_POS_CENTER);

  /* Header bar: [new] [undo|redo]   (tools)   [copy] [Save] */
  header = gtk_header_bar_new ();
  gtk_header_bar_set_show_close_button (GTK_HEADER_BAR (header), TRUE);
  gtk_window_set_titlebar (GTK_WINDOW (window), header);

  new_button = make_icon_button ("camera-photo-symbolic", "New screenshot",
                                 NULL, G_CALLBACK (new_screenshot_clicked), state);
  gtk_header_bar_pack_start (GTK_HEADER_BAR (header), new_button);

  history_box = make_linked_box ();
  state->undo_button = make_icon_button ("edit-undo-symbolic", "Undo", NULL,
                                         G_CALLBACK (undo_clicked), state);
  state->redo_button = make_icon_button ("edit-redo-symbolic", "Redo", NULL,
                                         G_CALLBACK (redo_clicked), state);
  gtk_box_pack_start (GTK_BOX (history_box), state->undo_button, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (history_box), state->redo_button, FALSE, FALSE, 0);
  gtk_widget_set_sensitive (state->undo_button, FALSE);
  gtk_widget_set_sensitive (state->redo_button, FALSE);
  gtk_header_bar_pack_start (GTK_HEADER_BAR (header), history_box);

  /* Tools and shapes are two linked groups sharing the title area. */
  title_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 10);
  tools = make_linked_box ();
  make_tool_button (state, tools, 0, GLYPH_SELECT, "Select annotations",
                    AUREL_EDITOR_TOOL_SELECT, -1);
  make_tool_button (state, tools, 1, GLYPH_PEN, "Pen",
                    AUREL_EDITOR_TOOL_PEN, -1);
  make_tool_button (state, tools, 2, GLYPH_HIGHLIGHTER, "Highlighter",
                    AUREL_EDITOR_TOOL_HIGHLIGHTER, -1);
  make_tool_button (state, tools, 3, GLYPH_ERASER, "Erase annotation",
                    AUREL_EDITOR_TOOL_ERASER, -1);
  make_tool_button (state, tools, 8, GLYPH_CROP, "Crop screenshot",
                    AUREL_EDITOR_TOOL_CROP, -1);
  gtk_box_pack_start (GTK_BOX (title_box), tools, FALSE, FALSE, 0);
  shapes = make_linked_box ();
  make_tool_button (state, shapes, 4, GLYPH_RECTANGLE, "Rectangle",
                    AUREL_EDITOR_TOOL_SHAPES, AUREL_ANNOTATION_RECTANGLE);
  make_tool_button (state, shapes, 5, GLYPH_ELLIPSE, "Ellipse",
                    AUREL_EDITOR_TOOL_SHAPES, AUREL_ANNOTATION_ELLIPSE);
  make_tool_button (state, shapes, 6, GLYPH_LINE, "Line",
                    AUREL_EDITOR_TOOL_SHAPES, AUREL_ANNOTATION_LINE);
  make_tool_button (state, shapes, 7, GLYPH_ARROW, "Arrow",
                    AUREL_EDITOR_TOOL_SHAPES, AUREL_ANNOTATION_ARROW);
  gtk_box_pack_start (GTK_BOX (title_box), shapes, FALSE, FALSE, 0);
  gtk_header_bar_set_custom_title (GTK_HEADER_BAR (header), title_box);

  /* pack_end places the first widget rightmost. */
  save_button = gtk_button_new_with_label ("Save");
  gtk_widget_set_tooltip_text (save_button, "Save screenshot (Ctrl+S)");
  add_class (save_button, "suggested-action");
  g_signal_connect (save_button, "clicked", G_CALLBACK (save_clicked), state);
  gtk_header_bar_pack_end (GTK_HEADER_BAR (header), save_button);
  copy_button = make_icon_button ("edit-copy-symbolic", "Copy screenshot (Ctrl+C)",
                                  NULL, G_CALLBACK (copy_clicked), state);
  gtk_header_bar_pack_end (GTK_HEADER_BAR (header), copy_button);

  outer = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_container_add (GTK_CONTAINER (window), outer);

  /* Tool options: only revealed for pen, highlighter and shapes. */
  options = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_container_set_border_width (GTK_CONTAINER (options), 6);
  gtk_widget_set_halign (options, GTK_ALIGN_CENTER);
  for (i = 0; i < G_N_ELEMENTS (swatch_colors); i++)
    gtk_box_pack_start (GTK_BOX (options), make_swatch (state, i), FALSE, FALSE, 0);
  state->color_button = gtk_color_button_new ();
  gtk_widget_set_tooltip_text (state->color_button, "Custom color");
  atk_object_set_name (gtk_widget_get_accessible (state->color_button), "Custom color");
  g_signal_connect (state->color_button, "color-set",
                    G_CALLBACK (custom_color_set), state);
  gtk_box_pack_start (GTK_BOX (options), state->color_button, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (options),
                      gtk_separator_new (GTK_ORIENTATION_VERTICAL), FALSE, FALSE, 6);
  state->width_scale = gtk_scale_new_with_range (GTK_ORIENTATION_HORIZONTAL,
                                                 1.0, 24.0, 1.0);
  gtk_scale_set_digits (GTK_SCALE (state->width_scale), 0);
  gtk_scale_set_draw_value (GTK_SCALE (state->width_scale), TRUE);
  gtk_scale_set_value_pos (GTK_SCALE (state->width_scale), GTK_POS_RIGHT);
  gtk_range_set_value (GTK_RANGE (state->width_scale), 3.0);
  gtk_widget_set_size_request (state->width_scale, 160, -1);
  gtk_widget_set_tooltip_text (state->width_scale, "Stroke thickness");
  atk_object_set_name (gtk_widget_get_accessible (state->width_scale),
                       "Stroke thickness");
  g_signal_connect (state->width_scale, "format-value",
                    G_CALLBACK (format_width), NULL);
  g_signal_connect (state->width_scale, "value-changed",
                    G_CALLBACK (style_changed), state);
  gtk_box_pack_start (GTK_BOX (options), state->width_scale, FALSE, FALSE, 0);

  state->options_revealer = gtk_revealer_new ();
  gtk_revealer_set_transition_type (GTK_REVEALER (state->options_revealer),
                                    GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
  gtk_container_add (GTK_CONTAINER (state->options_revealer), options);
  gtk_box_pack_start (GTK_BOX (outer), state->options_revealer, FALSE, FALSE, 0);
  crop_actions = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_container_set_border_width (GTK_CONTAINER (crop_actions), 6);
  gtk_widget_set_halign (crop_actions, GTK_ALIGN_CENTER);
  crop_apply = gtk_button_new_with_label ("Apply crop");
  crop_cancel = gtk_button_new_with_label ("Cancel");
  gtk_widget_set_tooltip_text (crop_apply, "Apply crop selection");
  gtk_widget_set_tooltip_text (crop_cancel, "Cancel crop selection");
  g_signal_connect (crop_apply, "clicked", G_CALLBACK (crop_apply_clicked), state);
  g_signal_connect (crop_cancel, "clicked", G_CALLBACK (crop_cancel_clicked), state);
  gtk_box_pack_start (GTK_BOX (crop_actions), crop_apply, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (crop_actions), crop_cancel, FALSE, FALSE, 0);
  state->crop_actions_revealer = gtk_revealer_new ();
  gtk_container_add (GTK_CONTAINER (state->crop_actions_revealer), crop_actions);
  gtk_box_pack_start (GTK_BOX (outer), state->crop_actions_revealer, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (outer),
                      gtk_separator_new (GTK_ORIENTATION_HORIZONTAL),
                      FALSE, FALSE, 0);

  /* Canvas */
  scroller = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroller),
                                  GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
  gtk_box_pack_start (GTK_BOX (outer), scroller, TRUE, TRUE, 0);
  state->canvas = aurel_editor_canvas_new (state->document);
  add_class (state->canvas, "view");
  gtk_container_add (GTK_CONTAINER (scroller), state->canvas);
  aurel_editor_canvas_set_adjustments (
      state->canvas,
      gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (scroller)),
      gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (scroller)));
  g_signal_connect (scroller, "size-allocate",
                    G_CALLBACK (viewport_size_allocated), state);

  /* Status bar: image size on the left, zoom controls on the right. */
  statusbar = gtk_action_bar_new ();
  image = aurel_editor_document_get_image (state->document);
  info_text = g_strdup_printf ("%d × %d px", gdk_pixbuf_get_width (image),
                               gdk_pixbuf_get_height (image));
  state->image_info = image_info = gtk_label_new (info_text);
  g_free (info_text);
  add_class (image_info, "dim-label");
  gtk_action_bar_pack_start (GTK_ACTION_BAR (statusbar), image_info);

  zoom_box = make_linked_box ();
  zoom_out = make_icon_button ("zoom-out-symbolic", "Zoom out (Ctrl+−)", "out",
                               G_CALLBACK (zoom_clicked), state);
  zoom_in = make_icon_button ("zoom-in-symbolic", "Zoom in (Ctrl++)", "in",
                              G_CALLBACK (zoom_clicked), state);
  state->zoom_label = gtk_button_new_with_label ("100%");
  gtk_widget_set_tooltip_text (state->zoom_label, "Actual size");
  g_object_set_data (G_OBJECT (state->zoom_label), "zoom-action", "actual");
  g_signal_connect (state->zoom_label, "clicked", G_CALLBACK (zoom_clicked), state);
  fit = gtk_button_new_with_label ("Fit");
  gtk_widget_set_tooltip_text (fit, "Fit to window (Ctrl+0)");
  g_object_set_data (G_OBJECT (fit), "zoom-action", "fit");
  g_signal_connect (fit, "clicked", G_CALLBACK (zoom_clicked), state);
  gtk_box_pack_start (GTK_BOX (zoom_box), zoom_out, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (zoom_box), state->zoom_label, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (zoom_box), zoom_in, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (zoom_box), fit, FALSE, FALSE, 0);
  gtk_action_bar_pack_end (GTK_ACTION_BAR (statusbar), zoom_box);
  gtk_box_pack_end (GTK_BOX (outer), statusbar, FALSE, FALSE, 0);

  aurel_editor_canvas_set_zoom_changed_callback (state->canvas,
                                                  zoom_changed, state);
  aurel_editor_canvas_set_history_changed_callback (state->canvas,
                                                     history_changed, state);
  {
    GdkRGBA color;
    gdk_rgba_parse (&color, swatch_colors[0]);
    gtk_color_chooser_set_rgba (GTK_COLOR_CHOOSER (state->color_button), &color);
    state->updating_swatches = TRUE;
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (state->swatches[0]), TRUE);
    state->updating_swatches = FALSE;
    aurel_editor_canvas_set_style (state->canvas, &color, 3.0);
  }

  g_signal_connect (window, "key-press-event",
                    G_CALLBACK (editor_key_press), state);
  g_signal_connect (window, "delete-event",
                    G_CALLBACK (editor_delete_event), state);
  gtk_widget_show_all (window);
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (state->tool_buttons[0]), TRUE);
  return window;
}
