/* XFCE Panel integration: the panel button, settings, IPC, and menu life cycle. */
#include <gtk/gtk.h>
#include <libxfce4panel/libxfce4panel.h>
#include "menu.h"
#include "settings.h"
#include "ipc.h"

typedef struct {
  XfcePanelPlugin *plugin;
  GtkWidget       *button;
  GtkWidget       *image;
  GtkWidget       *settings_dialog;
  StartMenu       *menu;
  MenuSettings     settings;
  StartIpc        *ipc;
  gboolean         ignore_toggle;
} StartPlugin;

static void
on_menu_hidden (gpointer data)
{
  StartPlugin *p = data;
  p->ignore_toggle = TRUE;
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (p->button), FALSE);
  p->ignore_toggle = FALSE;
  xfce_panel_plugin_block_autohide (p->plugin, FALSE);
}

static void
on_toggled (GtkToggleButton *button, StartPlugin *p)
{
  if (p->ignore_toggle)
    return;

  if (gtk_toggle_button_get_active (button))
    {
      /* A click on the button first deactivates (and hides) the open menu; without this
         guard it would immediately re-open. */
      if (start_menu_hidden_within (p->menu, 250 * 1000))
        {
          p->ignore_toggle = TRUE;
          gtk_toggle_button_set_active (button, FALSE);
          p->ignore_toggle = FALSE;
          return;
        }
      xfce_panel_plugin_block_autohide (p->plugin, TRUE);
      start_menu_popup (p->menu, GTK_WIDGET (button));
    }
  else
    start_menu_popdown (p->menu);
}

static void
on_ipc_open (gpointer data)
{
  StartPlugin *p = data;
  if (!start_menu_is_visible (p->menu))
    {
      p->ignore_toggle = TRUE;
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (p->button), TRUE);
      p->ignore_toggle = FALSE;
      xfce_panel_plugin_block_autohide (p->plugin, TRUE);
    }
  start_menu_popup (p->menu, p->button);
}

static void
on_ipc_close (gpointer data)
{
  StartPlugin *p = data;
  start_menu_popdown (p->menu);
}

static void
on_ipc_toggle (gpointer data)
{
  StartPlugin *p = data;
  if (start_menu_is_visible (p->menu))
    on_ipc_close (p);
  else
    on_ipc_open (p);
}

static void
on_settings_changed (const MenuSettings *settings, gpointer data)
{
  StartPlugin *p = data;
  p->settings = *settings;
  start_menu_apply_settings (p->menu, &p->settings);
}

static void
on_settings_dialog_destroy (GtkWidget *dialog, gpointer data)
{
  StartPlugin *p = data;
  (void) dialog;
  p->settings_dialog = NULL;
}

static void
on_configure_plugin (XfcePanelPlugin *plugin, StartPlugin *p)
{
  (void) plugin;
  if (p->settings_dialog != NULL)
    {
      gtk_window_present (GTK_WINDOW (p->settings_dialog));
      return;
    }
  p->settings_dialog = settings_dialog_show (p->plugin, &p->settings, on_settings_changed, p);
  g_signal_connect (p->settings_dialog, "destroy", G_CALLBACK (on_settings_dialog_destroy), p);
}

static gboolean
on_size_changed (XfcePanelPlugin *plugin, gint size, StartPlugin *p)
{
  gtk_widget_set_size_request (GTK_WIDGET (plugin), size, size);
  gtk_image_set_pixel_size (GTK_IMAGE (p->image), xfce_panel_plugin_get_icon_size (plugin));
  return TRUE;
}

static void
on_free_data (XfcePanelPlugin *plugin, StartPlugin *p)
{
  (void) plugin;
  if (p->settings_dialog != NULL)
    gtk_widget_destroy (p->settings_dialog);
  start_ipc_free (p->ipc);
  start_menu_free (p->menu);
  g_free (p);
}

static void
construct (XfcePanelPlugin *plugin)
{
  StartPlugin *p = g_new0 (StartPlugin, 1);

  p->plugin = plugin;
  settings_load (plugin, &p->settings);
  p->menu = start_menu_new (plugin);
  start_menu_apply_settings (p->menu, &p->settings);
  start_menu_set_hidden_callback (p->menu, on_menu_hidden, p);

  p->button = xfce_panel_create_toggle_button ();
  p->image = gtk_image_new_from_icon_name ("start-here", GTK_ICON_SIZE_BUTTON);
  gtk_container_add (GTK_CONTAINER (p->button), p->image);
  gtk_widget_set_tooltip_text (p->button, "Start Menu");
  gtk_container_add (GTK_CONTAINER (plugin), p->button);
  gtk_widget_show_all (p->button);
  xfce_panel_plugin_add_action_widget (plugin, p->button);
  xfce_panel_plugin_set_small (plugin, TRUE);
  xfce_panel_plugin_menu_show_configure (plugin);

  p->ipc = start_ipc_new (on_ipc_open, on_ipc_close, on_ipc_toggle, p);

  g_signal_connect (p->button, "toggled", G_CALLBACK (on_toggled), p);
  g_signal_connect (plugin, "size-changed", G_CALLBACK (on_size_changed), p);
  g_signal_connect (plugin, "configure-plugin", G_CALLBACK (on_configure_plugin), p);
  g_signal_connect (plugin, "free-data", G_CALLBACK (on_free_data), p);
}

XFCE_PANEL_PLUGIN_REGISTER (construct);
