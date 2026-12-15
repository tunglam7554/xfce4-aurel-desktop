#include "ui/popup.h"
#include "ui/controls.h"
#include "ui/media.h"
#include "ui/tile.h"

#define COLUMNS      2
#define GRID_GAP     8
#define POPUP_PAD    12
#define TITLE_HEIGHT 20
#define CONTROLS_HEIGHT 76
#define MEDIA_HEIGHT 92
#define POPUP_HEIGHT 480 /* Match the Bluetooth applet popup. */

/* Colours come from the active GTK theme, so light/dark themes just work. */
static const gchar *CSS =
  "window.cc-window, window.cc-window.background { background: transparent; }"
  ".cc-popup { background-color: @theme_bg_color; color: @theme_fg_color;"
  "  border-radius: 16px; border: 1px solid alpha(@theme_fg_color, 0.18); padding: 12px; }"
  ".cc-title { min-height: 20px; }"
  ".cc-popup.cc-nocomp { border-radius: 0; }"
  ".cc-title { font-weight: 600; opacity: 0.7; }"
  ".cc-media-title { font-weight: 700; }"
  ".cc-media-artist { opacity: 0.62; }"
  ".cc-media-time { font-size: 10px; opacity: 0.62; }"
  "button.cc-media-button:focus { outline: none; box-shadow: none; }"
  ".cc-media-progress { min-height: 4px; border-radius: 3px; }"
  ".cc-media-progress trough { min-height: 4px; border-radius: 3px; background-color: alpha(@theme_fg_color, 0.16); }"
  ".cc-media-progress progress { min-height: 4px; border-radius: 3px; background-color: @theme_selected_bg_color; }"
  ".cc-artwork { background-color: alpha(@theme_fg_color, 0.10); border-radius: 12px; padding: 0; border: none; }"
  "button.cc-tile { background-image: none; box-shadow: none; text-shadow: none;"
  "  background-color: alpha(@theme_fg_color, 0.08); color: @theme_fg_color;"
  "  border: 2px solid transparent; border-radius: 14px; padding: 0 12px; }"
  "button.cc-tile:hover { background-color: alpha(@theme_fg_color, 0.15); }"
  "button.cc-tile:focus { border-color: @theme_selected_bg_color; }"
  "button.cc-tile.active { background-color: @theme_selected_bg_color; color: @theme_selected_fg_color; }"
  "button.cc-tile.active:hover { background-color: shade(@theme_selected_bg_color, 1.12); }"
  "button.cc-tile.busy { opacity: 0.8; }"
  "button.cc-tile:disabled { opacity: 0.45; }"
  ".cc-tile-sub { font-size: smaller; opacity: 0.8; }";

static GtkCssProvider *css_provider;
static guint           css_refs;

struct _CcPopup {
  GtkWidget *window;
  GtkWidget *controls;
  GtkWidget *media;
};

static void
on_popup_show (GtkWidget *widget,
               gpointer   data)
{
  CcPopup *popup = data;
  cc_controls_refresh (popup->controls);
  cc_media_refresh (popup->media);
}

static void
css_ref (void)
{
  if (css_refs++ == 0)
    {
      css_provider = gtk_css_provider_new ();
      gtk_css_provider_load_from_data (css_provider, CSS, -1, NULL);
      gtk_style_context_add_provider_for_screen (gdk_screen_get_default (),
          GTK_STYLE_PROVIDER (css_provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
}

static void
css_unref (void)
{
  if (--css_refs == 0)
    {
      gtk_style_context_remove_provider_for_screen (gdk_screen_get_default (),
          GTK_STYLE_PROVIDER (css_provider));
      g_clear_object (&css_provider);
    }
}

static gboolean
on_key_press (GtkWidget *w, GdkEventKey *ev, gpointer data)
{
  if (ev->keyval == GDK_KEY_Escape)
    {
      gtk_widget_hide (w);
      return TRUE;
    }
  return FALSE;
}

static gboolean
on_focus_out (GtkWidget *w, GdkEventFocus *ev, gpointer data)
{
  gtk_widget_hide (w);
  return FALSE;
}

CcPopup *
cc_popup_new (CcManager *manager)
{
  CcPopup *popup = g_new0 (CcPopup, 1);
  GtkWidget *win, *box, *title, *grid, *separator, *media_separator, *spacer;
  GdkScreen *screen;
  GdkVisual *rgba;
  gboolean composited;
  GPtrArray *services = cc_manager_services (manager);

  css_ref ();

  win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  popup->window = win;
  gtk_window_set_decorated (GTK_WINDOW (win), FALSE);
  gtk_window_set_resizable (GTK_WINDOW (win), FALSE);
  gtk_window_set_skip_taskbar_hint (GTK_WINDOW (win), TRUE);
  gtk_window_set_skip_pager_hint (GTK_WINDOW (win), TRUE);
  gtk_window_set_keep_above (GTK_WINDOW (win), TRUE);
  gtk_window_set_type_hint (GTK_WINDOW (win), GDK_WINDOW_TYPE_HINT_DIALOG);
  gtk_window_stick (GTK_WINDOW (win));
  gtk_window_set_title (GTK_WINDOW (win), "Quick Settings");
  gtk_widget_set_size_request (win, -1, POPUP_HEIGHT);
  gtk_style_context_add_class (gtk_widget_get_style_context (win), "cc-window");

  screen = gtk_widget_get_screen (win);
  rgba = gdk_screen_get_rgba_visual (screen);
  composited = rgba != NULL && gdk_screen_is_composited (screen);
  if (composited)
    {
      gtk_widget_set_visual (win, rgba);
      gtk_widget_set_app_paintable (win, TRUE);
    }

  box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 10);
  gtk_style_context_add_class (gtk_widget_get_style_context (box), "cc-popup");
  if (!composited)   /* no alpha: rounded corners would show black corners */
    gtk_style_context_add_class (gtk_widget_get_style_context (box), "cc-nocomp");
  gtk_container_add (GTK_CONTAINER (win), box);

  title = gtk_label_new ("Quick Settings");
  gtk_label_set_xalign (GTK_LABEL (title), 0);
  gtk_style_context_add_class (gtk_widget_get_style_context (title), "cc-title");
  gtk_box_pack_start (GTK_BOX (box), title, FALSE, FALSE, 0);

  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), GRID_GAP);
  gtk_grid_set_column_spacing (GTK_GRID (grid), GRID_GAP);
  gtk_grid_set_column_homogeneous (GTK_GRID (grid), TRUE);
  gtk_grid_set_row_homogeneous (GTK_GRID (grid), TRUE);
  gtk_widget_set_halign (grid, GTK_ALIGN_CENTER);
  gtk_box_pack_start (GTK_BOX (box), grid, FALSE, FALSE, 0);

  for (guint i = 0; i < services->len; i++)
    gtk_grid_attach (GTK_GRID (grid), cc_tile_new (g_ptr_array_index (services, i)),
                     i % COLUMNS, i / COLUMNS, 1, 1);

  separator = gtk_separator_new (GTK_ORIENTATION_HORIZONTAL);
  gtk_box_pack_start (GTK_BOX (box), separator, FALSE, FALSE, 0);

  popup->controls = cc_controls_new ();
  gtk_widget_set_size_request (popup->controls, -1, CONTROLS_HEIGHT);
  gtk_box_pack_start (GTK_BOX (box), popup->controls, FALSE, FALSE, 0);

  media_separator = gtk_separator_new (GTK_ORIENTATION_HORIZONTAL);
  gtk_box_pack_start (GTK_BOX (box), media_separator, FALSE, FALSE, 0);

  popup->media = cc_media_new ();
  gtk_widget_set_size_request (popup->media, -1, MEDIA_HEIGHT);
  gtk_box_pack_start (GTK_BOX (box), popup->media, FALSE, FALSE, 0);

  /* Keep the content at natural height; put any remaining popup space below it. */
  spacer = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_box_pack_start (GTK_BOX (box), spacer, TRUE, TRUE, 0);

  {
    /* Fixed popup size: depends only on the tile count, never on text/state. */
    gint w = COLUMNS * CC_TILE_WIDTH + (COLUMNS - 1) * GRID_GAP + 2 * POPUP_PAD + 2;
    gtk_widget_set_size_request (box, w, POPUP_HEIGHT);
    gtk_window_set_default_size (GTK_WINDOW (win), w, POPUP_HEIGHT);
  }
  g_signal_connect (win, "show", G_CALLBACK (on_popup_show), popup);
  g_signal_connect (win, "key-press-event", G_CALLBACK (on_key_press), NULL);
  g_signal_connect (win, "focus-out-event", G_CALLBACK (on_focus_out), NULL);
  gtk_widget_show_all (box);   /* the window itself is shown by the owner */
  return popup;
}

GtkWindow *
cc_popup_window (CcPopup *popup)
{
  return GTK_WINDOW (popup->window);
}

void
cc_popup_free (CcPopup *popup)
{
  if (popup == NULL)
    return;
  gtk_widget_destroy (popup->window);
  css_unref ();
  g_free (popup);
}
