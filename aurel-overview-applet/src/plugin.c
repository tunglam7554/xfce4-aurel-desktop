#define WNCK_I_KNOW_THIS_IS_UNSTABLE

#include <gtk/gtk.h>
#include <libwnck/libwnck.h>
#include <pango/pangocairo.h>
#include <libxfce4panel/libxfce4panel.h>
#include <libxfce4util/libxfce4util.h>
#include "overview.h"
#include "workspace.h"
#include "utils.h"

typedef struct {
  XfcePanelPlugin *plugin;
  GtkWidget       *button;
  GtkWidget       *icon;
  Overview        *overview;
  WnckScreen      *screen;
  gdouble          scroll_delta;
} Plugin;

static void
update_workspace_indicator (Plugin *p)
{
  if (p->screen != NULL && p->icon != NULL)
    {
      wnck_screen_force_update (p->screen);
      gtk_widget_queue_draw (p->icon);
    }
}

static void
cairo_rounded_rectangle (cairo_t *cr,
                         gdouble  x,
                         gdouble  y,
                         gdouble  width,
                         gdouble  height,
                         gdouble  radius)
{
  const gdouble r = MIN (radius, MIN (width, height) / 2.0);
  const gdouble pi = G_PI;

  cairo_new_sub_path (cr);
  cairo_arc (cr, x + width - r, y + r, r, -pi / 2.0, 0.0);
  cairo_arc (cr, x + width - r, y + height - r, r, 0.0, pi / 2.0);
  cairo_arc (cr, x + r, y + height - r, r, pi / 2.0, pi);
  cairo_arc (cr, x + r, y + r, r, pi, 3.0 * pi / 2.0);
  cairo_close_path (cr);
}

static gboolean
on_indicator_draw (GtkWidget *widget, cairo_t *cr, Plugin *p)
{
  gint width = gtk_widget_get_allocated_width (widget);
  gint height = gtk_widget_get_allocated_height (widget);
  gint number = 1;
  gdouble side, x, y;
  PangoLayout *layout;
  PangoFontDescription *font;
  gchar *label;
  gint text_width, text_height;
  GdkRGBA foreground;
  GtkStyleContext *style;

  if (p->screen != NULL)
    {
      WnckWorkspace *active;
      wnck_screen_force_update (p->screen);
      active = wnck_screen_get_active_workspace (p->screen);
      if (active != NULL)
        number = wnck_workspace_get_number (active) + 1;
    }

  /* Use the active GTK foreground so the indicator follows the panel theme. */
  style = gtk_widget_get_style_context (widget);
  gtk_style_context_get_color (style,
                               gtk_widget_get_state_flags (widget),
                               &foreground);
  side = MIN (width, height) * 0.55;
  x = (width - side) / 2.0;
  y = (height - side) / 2.0;
  cairo_rounded_rectangle (cr, x + 0.75, y + 0.75,
                           side - 1.5, side - 1.5, side * 0.13);
  cairo_set_source_rgba (cr, foreground.red, foreground.green,
                         foreground.blue, foreground.alpha);
  cairo_set_line_width (cr, 1.5);
  cairo_stroke (cr);

  label = g_strdup_printf ("%d", number);
  layout = gtk_widget_create_pango_layout (widget, label);
  font = pango_font_description_new ();
  pango_font_description_set_family (font, "Sans");
  pango_font_description_set_weight (font, PANGO_WEIGHT_BOLD);
  pango_font_description_set_absolute_size (font, side * 0.52 * PANGO_SCALE);
  pango_layout_set_font_description (layout, font);
  pango_layout_get_pixel_size (layout, &text_width, &text_height);

  cairo_set_source_rgba (cr, foreground.red, foreground.green,
                         foreground.blue, foreground.alpha);
  cairo_move_to (cr, (width - text_width) / 2.0,
                 (height - text_height) / 2.0);
  pango_cairo_show_layout (cr, layout);

  pango_font_description_free (font);
  g_object_unref (layout);
  g_free (label);
  return FALSE;
}

static void
on_icon_style_updated (GtkWidget *widget, Plugin *p)
{
  (void) p;
  gtk_widget_queue_draw (widget);
}

static void
on_screen_changed (WnckScreen *screen, WnckWorkspace *workspace, Plugin *p)
{
  (void) screen;
  (void) workspace;
  update_workspace_indicator (p);
}

static void
activate_relative_workspace (Plugin *p, gint direction, guint32 timestamp)
{
  gint count, current, target;
  WnckWorkspace *active, *next;

  if (p->screen == NULL)
    return;

  wnck_screen_force_update (p->screen);
  count = wnck_screen_get_workspace_count (p->screen);
  active = wnck_screen_get_active_workspace (p->screen);
  if (count <= 1 || active == NULL)
    return;

  current = wnck_workspace_get_number (active);
  target = (current + direction + count) % count;
  next = wnck_screen_get_workspace (p->screen, target);
  if (next != NULL)
    wnck_workspace_activate (next, timestamp);
}

static gboolean
on_icon_scroll (GtkWidget *widget, GdkEventScroll *event, Plugin *p)
{
  gdouble dx = 0.0, dy = 0.0;
  gint direction = 0;
  (void) widget;

  if (event->direction == GDK_SCROLL_UP)
    direction = -1;
  else if (event->direction == GDK_SCROLL_DOWN)
    direction = 1;
  else if (event->direction == GDK_SCROLL_SMOOTH &&
           gdk_event_get_scroll_deltas ((GdkEvent *) event, &dx, &dy))
    {
      if (dy == 0.0)
        return TRUE;

      p->scroll_delta += dy;
      if (p->scroll_delta >= 1.0)
        {
          direction = 1;
          p->scroll_delta -= 1.0;
        }
      else if (p->scroll_delta <= -1.0)
        {
          direction = -1;
          p->scroll_delta += 1.0;
        }
    }
  else
    return FALSE;

  if (direction != 0)
    activate_relative_workspace (p, direction, event->time);
  return TRUE;
}

static void
on_toggled (GtkToggleButton *button, Plugin *p)
{
  if (gtk_toggle_button_get_active (button))
    overview_show (p->overview, p->button);
  else
    overview_hide (p->overview);
}

static void
on_overview_closed (gpointer data)
{
  Plugin *p = data;
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (p->button), FALSE);
}

static gboolean
on_remote_event (XfcePanelPlugin *plugin,
                 const gchar     *name,
                 const GValue    *value,
                 gpointer         data)
{
  Plugin *p = data;
  gboolean active = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (p->button));
  (void) plugin;
  (void) value;

  if (g_strcmp0 (name, "open") == 0)
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (p->button), TRUE);
  else if (g_strcmp0 (name, "close") == 0)
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (p->button), FALSE);
  else if (g_strcmp0 (name, "toggle") == 0)
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (p->button), !active);
  else
    return FALSE;

  return TRUE;
}

static gboolean
on_size_changed (XfcePanelPlugin *xp, gint size, Plugin *p)
{
  gint rows = MAX (1, xfce_panel_plugin_get_nrows (xp));
  gint icon_px = MAX (12, size / rows - 12);
  gtk_widget_set_size_request (GTK_WIDGET (xp), size, size);
  gtk_widget_set_size_request (p->icon, icon_px, icon_px);
  gtk_widget_queue_draw (p->icon);
  return TRUE;
}

static void
on_free_data (XfcePanelPlugin *xp, Plugin *p)
{
  (void) xp;
  if (p->screen != NULL)
    g_signal_handlers_disconnect_by_data (p->screen, p);
  overview_free (p->overview);
  g_free (p);
}

static void
plugin_construct (XfcePanelPlugin *xp)
{
  Plugin *p = g_new0 (Plugin, 1);

  /* Create the shared libwnck handle before using the default screen. */
  utils_wnck_handle ();
  p->screen = wnck_handle_get_default_screen (utils_wnck_handle ());
  if (p->screen != NULL)
    {
      wnck_screen_force_update (p->screen);
      g_signal_connect (p->screen, "active-workspace-changed",
                        G_CALLBACK (on_screen_changed), p);
      g_signal_connect (p->screen, "workspace-created",
                        G_CALLBACK (on_screen_changed), p);
      g_signal_connect (p->screen, "workspace-destroyed",
                        G_CALLBACK (on_screen_changed), p);
    }

  xfce_textdomain ("xfce4-workspace-overview", NULL, "UTF-8");
  p->plugin = xp;
  p->overview = overview_new (on_overview_closed, p);

  p->button = xfce_panel_create_toggle_button ();
  p->icon = gtk_drawing_area_new ();
  gtk_widget_set_size_request (p->icon, 22, 22);
  gtk_widget_set_valign (p->icon, GTK_ALIGN_CENTER);
  gtk_widget_set_halign (p->icon, GTK_ALIGN_CENTER);
  /* Listen on every level: the panel may receive wheel events on the
   * plugin container instead of forwarding them to the child widgets. */
  gtk_widget_add_events (GTK_WIDGET (xp),
                         GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
  gtk_widget_add_events (p->button,
                         GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
  gtk_widget_add_events (p->icon,
                         GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
  gtk_container_add (GTK_CONTAINER (p->button), p->icon);
  gtk_widget_set_tooltip_text (p->button,
      "Workspace Overview — scroll to switch workspace");
  gtk_container_add (GTK_CONTAINER (xp), p->button);
  xfce_panel_plugin_add_action_widget (xp, p->button);
  gtk_widget_show_all (p->button);

  g_signal_connect (p->icon, "draw", G_CALLBACK (on_indicator_draw), p);
  g_signal_connect (p->icon, "style-updated",
                    G_CALLBACK (on_icon_style_updated), p);
  /* Use after-handlers so GTK's default button handling cannot swallow the
   * event before our workspace switch callback sees it. Returning TRUE stops
   * the same event from being handled again by the parent widget. */
  g_signal_connect_after (p->icon, "scroll-event",
                          G_CALLBACK (on_icon_scroll), p);
  g_signal_connect_after (p->button, "scroll-event",
                          G_CALLBACK (on_icon_scroll), p);
  g_signal_connect_after (xp, "scroll-event",
                          G_CALLBACK (on_icon_scroll), p);
  g_signal_connect (p->button, "toggled", G_CALLBACK (on_toggled), p);
  g_signal_connect (xp, "size-changed", G_CALLBACK (on_size_changed), p);
  g_signal_connect (xp, "remote-event", G_CALLBACK (on_remote_event), p);
  g_signal_connect (xp, "free-data", G_CALLBACK (on_free_data), p);
  on_size_changed (xp, xfce_panel_plugin_get_size (xp), p);
  update_workspace_indicator (p);
}

XFCE_PANEL_PLUGIN_REGISTER (plugin_construct);
