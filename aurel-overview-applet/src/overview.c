#include "overview.h"
#include "workspace.h"
#include "window.h"

/* Visual state driven by the open/close animator. Content and wallpaper
 * are independent so the motion can feel like Mission Control / iOS. */
typedef struct {
  double content_scale;
  double content_opacity;
  double content_ty;   /* px; positive = downward */
  double dim_opacity;  /* 0 .. OVERVIEW_DIM */
  double bg_scale;
} AnimVisual;

struct _Overview {
  GtkWidget         *window;
  GtkWidget         *background;
  GtkWidget         *content;
  GtkWidget         *zoom_layer;
  WindowGrid        *grid;
  WorkspaceStrip    *strip;
  cairo_surface_t   *background_image;   /* tiny blurred wallpaper, own ref */
  cairo_surface_t   *snapshot;
  gint               background_workspace;
  AnimVisual         visual;
  guint              animation_id;
  guint              open_idle_id;
  gboolean           closing;
  gboolean           animating;
  OverviewClosedFunc closed_cb;
  gpointer           closed_data;
};

/* Short, symmetric ease-in-out transitions feel responsive in both directions. */
#define OVERVIEW_OPEN_MS          320
#define OVERVIEW_CLOSE_MS         260

#define OVERVIEW_DIM              0.52

/* The backdrop is a heavily blurred wallpaper, so it is decoded straight to
 * a tiny image (about 1/20 of the screen width, like the old blur step) and
 * smoothly scaled up when drawn. */
#define BACKGROUND_BLUR_DIM       112

#define CONTENT_SCALE_REST        1.0
#define CONTENT_SCALE_OPEN_START  1.25
#define CONTENT_SCALE_CLOSE_END   1.25

/* Wallpaper parallax mirrors content: settle down on open, lift on close. */
#define BG_SCALE_REST             1.0
#define BG_SCALE_OPEN_START       1.02
#define BG_SCALE_CLOSE_END        1.02

typedef struct {
  Overview  *overview;
  AnimVisual from;
  AnimVisual to;
  gint64     start_time;
  gint       duration_us;
  gboolean   closing;
} OverviewAnimation;

static AnimVisual
anim_visual_rest (void)
{
  AnimVisual v = {
    .content_scale = CONTENT_SCALE_REST,
    .content_opacity = 1.0,
    .content_ty = 0.0,
    .dim_opacity = OVERVIEW_DIM,
    .bg_scale = BG_SCALE_REST,
  };
  return v;
}

static AnimVisual
anim_visual_open_start (void)
{
  AnimVisual v = {
    .content_scale = CONTENT_SCALE_OPEN_START,
    .content_opacity = 0.0,
    .content_ty = 0.0,
    .dim_opacity = 0.0,
    .bg_scale = BG_SCALE_OPEN_START,
  };
  return v;
}

static AnimVisual
anim_visual_close_end (void)
{
  AnimVisual v = {
    .content_scale = CONTENT_SCALE_CLOSE_END,
    .content_opacity = 0.0,
    .content_ty = 0.0,
    .dim_opacity = 0.0,
    .bg_scale = BG_SCALE_CLOSE_END,
  };
  return v;
}

static AnimVisual
anim_visual_lerp (const AnimVisual *a, const AnimVisual *b, double t)
{
  AnimVisual v;
  v.content_scale = a->content_scale + (b->content_scale - a->content_scale) * t;
  v.content_opacity = a->content_opacity + (b->content_opacity - a->content_opacity) * t;
  v.content_ty = a->content_ty + (b->content_ty - a->content_ty) * t;
  v.dim_opacity = a->dim_opacity + (b->dim_opacity - a->dim_opacity) * t;
  v.bg_scale = a->bg_scale + (b->bg_scale - a->bg_scale) * t;
  return v;
}

/* Cubic ease-in-out: zero velocity at both ends, including reversals. */
static double
ease_in_out_cubic (double t)
{
  double u;
  if (t < 0.5)
    return 4.0 * t * t * t;
  u = -2.0 * t + 2.0;
  return 1.0 - u * u * u / 2.0;
}

static gboolean
animations_enabled (void)
{
  gboolean enabled = TRUE;
  GtkSettings *settings = gtk_settings_get_default ();
  if (settings != NULL)
    g_object_get (settings, "gtk-enable-animations", &enabled, NULL);
  return enabled;
}

static void
cancel_open_idle (Overview *ov)
{
  if (ov->open_idle_id != 0)
    {
      g_source_remove (ov->open_idle_id);
      ov->open_idle_id = 0;
    }
}

static void
stop_animation_tick (Overview *ov)
{
  if (ov->animation_id != 0)
    {
      gtk_widget_remove_tick_callback (ov->window, ov->animation_id);
      ov->animation_id = 0;
    }
  ov->animating = FALSE;
}

static void
update_background (Overview *ov, WnckWorkspace *ws)
{
  gint index;
  cairo_surface_t *source;

  if (ov->strip == NULL || ws == NULL)
    return;
  index = wnck_workspace_get_number (ws);
  ov->background_workspace = index;
  g_clear_pointer (&ov->background_image, cairo_surface_destroy);
  /* Borrowed from the strip's wallpaper cache: decoded once, not per open. */
  source = workspace_strip_wallpaper (ov->strip, index, BACKGROUND_BLUR_DIM);
  if (source != NULL)
    ov->background_image = cairo_surface_reference (source);
  gtk_widget_queue_draw (ov->background);
}

static gboolean
on_background_draw (GtkWidget *widget, cairo_t *cr, gpointer data)
{
  Overview *ov = data;
  gint width = gtk_widget_get_allocated_width (widget);
  gint height = gtk_widget_get_allocated_height (widget);

  if (ov->background_image != NULL)
    {
      gint iw = cairo_image_surface_get_width (ov->background_image);
      gint ih = cairo_image_surface_get_height (ov->background_image);
      double scale = MAX ((double) width / iw, (double) height / ih) *
                     ov->visual.bg_scale;
      double dw = iw * scale, dh = ih * scale;
      double dim = CLAMP (ov->visual.dim_opacity, 0.0, 1.0);

      /* image * (1 - dim) over black == image, then a black dim layer, but
       * in two full-screen passes per animation frame instead of three,
       * and without converting a full-size pixbuf every frame. */
      cairo_set_source_rgb (cr, 0, 0, 0);
      cairo_paint (cr);
      cairo_save (cr);
      cairo_translate (cr, (width - dw) / 2.0, (height - dh) / 2.0);
      cairo_scale (cr, scale, scale);
      cairo_set_source_surface (cr, ov->background_image, 0, 0);
      cairo_pattern_set_filter (cairo_get_source (cr), CAIRO_FILTER_BILINEAR);
      cairo_pattern_set_extend (cairo_get_source (cr), CAIRO_EXTEND_PAD);
      cairo_paint_with_alpha (cr, 1.0 - dim);
      cairo_restore (cr);
      return TRUE;
    }

  cairo_set_source_rgb (cr, 0.08, 0.08, 0.10);
  cairo_paint (cr);
  cairo_set_source_rgba (cr, 0, 0, 0, ov->visual.dim_opacity);
  cairo_paint (cr);
  return TRUE;
}

static gboolean
on_zoom_layer_draw (GtkWidget *widget, cairo_t *cr, gpointer data)
{
  Overview *ov = data;
  GtkAllocation alloc;
  gint sw, sh;
  double opacity = ov->visual.content_opacity;

  (void) widget;
  if (ov->snapshot == NULL || opacity <= 0.001)
    return TRUE;

  gtk_widget_get_allocation (ov->zoom_layer, &alloc);
  sw = cairo_image_surface_get_width (ov->snapshot);
  sh = cairo_image_surface_get_height (ov->snapshot);

  cairo_save (cr);
  cairo_translate (cr,
                   alloc.width / 2.0,
                   alloc.height / 2.0 + ov->visual.content_ty);
  cairo_scale (cr, ov->visual.content_scale, ov->visual.content_scale);
  cairo_translate (cr, -sw / 2.0, -sh / 2.0);
  cairo_set_source_surface (cr, ov->snapshot, 0, 0);
  cairo_paint_with_alpha (cr, opacity);
  cairo_restore (cr);
  return TRUE;
}

static void
clear_snapshot (Overview *ov)
{
  g_clear_pointer (&ov->snapshot, cairo_surface_destroy);
  if (ov->zoom_layer != NULL)
    gtk_widget_hide (ov->zoom_layer);
}

/* Capture live content at full opacity into a transparent ARGB surface.
 * Reuses an existing snapshot when the live tree is already hidden so
 * mid-animation reversals do not snapshot an invisible widget tree. */
static void
ensure_snapshot (Overview *ov, gboolean force)
{
  GtkAllocation alloc;
  cairo_t *cr;
  gboolean content_live;

  content_live = gtk_widget_get_opacity (ov->content) > 0.01;
  if (!force && ov->snapshot != NULL && !content_live)
    return;

  clear_snapshot (ov);
  gtk_widget_get_allocation (ov->content, &alloc);
  if (alloc.width <= 1 || alloc.height <= 1)
    return;

  ov->snapshot = cairo_image_surface_create (CAIRO_FORMAT_ARGB32,
                                             alloc.width, alloc.height);
  if (cairo_surface_status (ov->snapshot) != CAIRO_STATUS_SUCCESS)
    {
      g_clear_pointer (&ov->snapshot, cairo_surface_destroy);
      return;
    }

  cr = cairo_create (ov->snapshot);
  /* Transparent clear — avoids black frames behind faded content. */
  cairo_set_operator (cr, CAIRO_OPERATOR_CLEAR);
  cairo_paint (cr);
  cairo_set_operator (cr, CAIRO_OPERATOR_OVER);

  /* gtk_widget_draw ignores GdkWindow opacity, but force 1.0 so any
   * opacity-sensitive child drawing paths still see a live tree. */
  gtk_widget_set_opacity (ov->content, 1.0);
  gtk_widget_draw (ov->content, cr);
  cairo_destroy (cr);

  gtk_widget_set_opacity (ov->content, 0.0);
  gtk_widget_show (ov->zoom_layer);
  gtk_widget_queue_draw (ov->zoom_layer);
}

static void
queue_anim_redraw (Overview *ov)
{
  gtk_widget_queue_draw (ov->background);
  if (ov->snapshot != NULL)
    gtk_widget_queue_draw (ov->zoom_layer);
}

static void
apply_visual (Overview *ov, const AnimVisual *v)
{
  ov->visual = *v;
  if (ov->snapshot == NULL)
    gtk_widget_set_opacity (ov->content, v->content_opacity);
  queue_anim_redraw (ov);
}

static void
notify_closed (Overview *ov)
{
  if (ov->closed_cb != NULL)
    ov->closed_cb (ov->closed_data);
}

static void
finish_hide (Overview *ov)
{
  gboolean activated_window = FALSE;

  cancel_open_idle (ov);
  stop_animation_tick (ov);
  clear_snapshot (ov);

  /* Raise the chosen window/desktop only after the close animation so it
   * does not appear above the overview mid-transition. */
  if (ov->grid != NULL)
    activated_window = window_grid_run_pending_activate (ov->grid);
  if (!activated_window)
    workspace_strip_activate_selected (ov->strip);

  gtk_widget_hide (ov->window);
  if (ov->grid != NULL)
    window_grid_set_visible (ov->grid, FALSE);
  ov->closing = FALSE;
  ov->visual = anim_visual_rest ();
  gtk_widget_set_opacity (ov->content, 1.0);
  gtk_widget_set_opacity (ov->window, 1.0);
  notify_closed (ov);
}

static void
finish_show (Overview *ov)
{
  stop_animation_tick (ov);
  ov->closing = FALSE;
  ov->visual = anim_visual_rest ();
  /* Restore live widgets before dropping the snapshot to avoid a blank frame. */
  gtk_widget_set_opacity (ov->content, 1.0);
  clear_snapshot (ov);
  gtk_widget_queue_draw (ov->background);
  /* Start live preview refresh only now: capturing windows while the open
   * animation plays costs frames and the animation shows a snapshot anyway. */
  if (ov->grid != NULL)
    window_grid_set_visible (ov->grid, TRUE);
}

static gboolean
overview_animation_tick (GtkWidget *widget, GdkFrameClock *clock, gpointer data)
{
  OverviewAnimation *animation = data;
  Overview *ov = animation->overview;
  gint64 now = gdk_frame_clock_get_frame_time (clock);
  double progress, eased;

  (void) widget;
  if (animation->start_time == 0)
    animation->start_time = now;

  progress = (now - animation->start_time) / (double) animation->duration_us;
  if (progress >= 1.0)
    progress = 1.0;

  eased = ease_in_out_cubic (progress);

  {
    AnimVisual frame = anim_visual_lerp (&animation->from, &animation->to, eased);
    apply_visual (ov, &frame);
  }

  if (progress < 1.0)
    return G_SOURCE_CONTINUE;

  ov->animation_id = 0;
  ov->animating = FALSE;
  if (animation->closing)
    finish_hide (ov);
  else
    finish_show (ov);
  return G_SOURCE_REMOVE;
}

static void
start_animation (Overview *ov, gboolean closing)
{
  OverviewAnimation *animation;
  AnimVisual target;

  stop_animation_tick (ov);

  target = closing ? anim_visual_close_end () : anim_visual_rest ();

  /* Capture once when live content is visible; reuse across reversals. */
  ensure_snapshot (ov, FALSE);
  gtk_widget_set_opacity (ov->content, 0.0);

  animation = g_new0 (OverviewAnimation, 1);
  animation->overview = ov;
  animation->from = ov->visual;
  animation->to = target;
  animation->duration_us = (closing ? OVERVIEW_CLOSE_MS : OVERVIEW_OPEN_MS) * 1000;
  animation->closing = closing;
  ov->closing = closing;
  ov->animating = TRUE;
  ov->animation_id = gtk_widget_add_tick_callback (ov->window,
      overview_animation_tick, animation, g_free);
}

static gboolean
begin_open_animation (gpointer data)
{
  Overview *ov = data;
  ov->open_idle_id = 0;
  if (!gtk_widget_get_visible (ov->window) || ov->closing)
    {
      gtk_widget_set_opacity (ov->window, 1.0);
      return G_SOURCE_REMOVE;
    }
  /* Prepare content before revealing the overview. */
  ov->visual = anim_visual_open_start ();
  ensure_snapshot (ov, TRUE);
  /* Reveal background and content together. */
  gtk_widget_set_opacity (ov->window, 1.0);
  start_animation (ov, FALSE);

  return G_SOURCE_REMOVE;
}

void
overview_hide (Overview *ov)
{
  if (!gtk_widget_get_visible (ov->window))
    return;
  if (ov->closing && ov->animating)
    return;

  cancel_open_idle (ov);

  if (!animations_enabled ())
    {
      finish_hide (ov);
      return;
    }

  /* Closed before the open idle could snapshot — nothing to animate. */
  if (!ov->animating && ov->snapshot == NULL &&
      ov->visual.content_opacity < 0.01)
    {
      finish_hide (ov);
      return;
    }

  start_animation (ov, TRUE);
}

static gboolean
on_key_press (GtkWidget *w, GdkEventKey *ev, Overview *ov)
{
  GtkDirectionType dir;
  gboolean in_strip, in_grid;
  (void) w;

  if (ev->keyval == GDK_KEY_Escape)
    {
      overview_hide (ov);
      return TRUE;
    }
  if (ev->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK))
    return FALSE;

  switch (ev->keyval)
    {
    case GDK_KEY_Left:  case GDK_KEY_KP_Left:  dir = GTK_DIR_LEFT;  break;
    case GDK_KEY_Right: case GDK_KEY_KP_Right: dir = GTK_DIR_RIGHT; break;
    case GDK_KEY_Up:    case GDK_KEY_KP_Up:    dir = GTK_DIR_UP;    break;
    case GDK_KEY_Down:  case GDK_KEY_KP_Down:  dir = GTK_DIR_DOWN;  break;
    default: return FALSE;     /* Tab, Enter, Delete, F2 ... go to the focused card */
    }

  in_strip = ov->strip != NULL && workspace_strip_has_focus (ov->strip);
  in_grid = ov->grid != NULL && window_grid_has_focus (ov->grid);

  if (!in_strip && !in_grid)
    {
      if (ov->strip != NULL)
        workspace_strip_focus_selected (ov->strip);
      return TRUE;
    }
  if (in_strip)
    {
      if (dir == GTK_DIR_DOWN)
        {
          if (ov->grid != NULL)
            window_grid_focus_first (ov->grid);
        }
      else
        workspace_strip_navigate (ov->strip, dir);
      return TRUE;
    }
  /* In the window grid: Up from the first row returns to the selected desktop. */
  if (!window_grid_navigate (ov->grid, dir) && dir == GTK_DIR_UP && ov->strip != NULL)
    workspace_strip_focus_selected (ov->strip);
  return TRUE;
}

/* Phase 1: any click on the empty overlay closes it. Later phases will
 * restrict this to the background so cards and thumbnails stay clickable. */
static gboolean
on_button_press (GtkWidget *w, GdkEventButton *ev, Overview *ov)
{
  (void) w; (void) ev;
  overview_hide (ov);
  return TRUE;
}

static gboolean
on_delete (GtkWidget *w, GdkEvent *ev, Overview *ov)
{
  (void) w; (void) ev;
  overview_hide (ov);
  return TRUE; /* keep the window alive, just hide it */
}

static void
on_selected (WnckWorkspace *ws, gpointer data)
{
  Overview *ov = data;
  update_background (ov, ws);
  if (ov->grid != NULL)
    window_grid_show_workspace (ov->grid, ws);
}

static void
on_activated (gpointer data)
{
  overview_hide (data);
}

static gboolean
ov_preview (cairo_t *cr, gint index, gint w, gint h, gpointer data)
{
  Overview *ov = data;
  return ov->grid != NULL && window_grid_draw_workspace (ov->grid, cr, index, w, h);
}

static void
ov_changed (gpointer data)
{
  Overview *ov = data;
  workspace_strip_queue_redraw (ov->strip);
}

/* Monitors added/removed: the overlay geometry would be stale, so close it. */
static void
on_monitors_changed (GdkDisplay *d, GdkMonitor *m, Overview *ov)
{
  (void) d; (void) m;
  overview_hide (ov);
}

Overview *
overview_new (OverviewClosedFunc closed_cb, gpointer data)
{
  Overview *ov = g_new0 (Overview, 1);
  GtkWidget *overlay, *vbox;
  GtkCssProvider *css;

  ov->background_workspace = -1;
  ov->visual = anim_visual_rest ();
  ov->closed_cb = closed_cb;
  ov->closed_data = data;

  ov->window = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title (GTK_WINDOW (ov->window), "Workspace Overview");
  gtk_window_set_decorated (GTK_WINDOW (ov->window), FALSE);
  gtk_window_set_skip_taskbar_hint (GTK_WINDOW (ov->window), TRUE);
  gtk_window_set_skip_pager_hint (GTK_WINDOW (ov->window), TRUE);
  gtk_window_set_keep_above (GTK_WINDOW (ov->window), TRUE);
  gtk_widget_add_events (ov->window, GDK_BUTTON_PRESS_MASK);
  gtk_widget_set_name (ov->window, "workspace-overview");

  css = gtk_css_provider_new ();
  gtk_css_provider_load_from_data (css,
    "#workspace-overview { background-color: transparent; }"
    "#workspace-overview label { color: #fff; }"
    "#workspace-overview .ws-card label { background: transparent; box-shadow: none; }"
    "#workspace-overview .ws-card .ws-name { background: transparent;"
    "  background-image: none; border: none; box-shadow: none; }"
    "#workspace-overview .ws-name.selected {"
    "  background-color: @theme_selected_bg_color; color: #fff;"
    "  border-radius: 4px; padding: 2px 6px; font-weight: bold; }"
    "#workspace-overview .ws-card .ws-name-row { background: transparent;"
    "  background-image: none; }"
    "#workspace-overview .ws-card { background-color: transparent;"
    "  border: 4px solid transparent; border-radius: 12px; padding: 8px;"
    "  transition: background-color 120ms, border-color 120ms; }"
    "#workspace-overview .ws-card:hover { background-color: transparent; }"
    "#workspace-overview .ws-card.new-workspace.hovered,"
    "#workspace-overview .ws-card.drop-target {"
    "  background-color: rgba(255,255,255,0.12);"
    "  border-color: @theme_selected_bg_color; }"
    "#workspace-overview .ws-card.selected { border-color: @theme_selected_bg_color;"
    "  background-color: transparent; }"
    "#workspace-overview .ws-card:focus { outline: 2px dashed #fff; outline-offset: -4px; }"
    "#workspace-overview .ws-close { background: rgba(0,0,0,0.65); color: #fff;"
    "  border-radius: 12px; min-width: 24px; min-height: 24px; padding: 0;"
    "  border: none; }"
    "#workspace-overview .ws-close:hover { background: #e5484d; }"
    "#workspace-overview .win-card-container { background: transparent;"
    "  background-image: none; box-shadow: none;"
    "  border: 2px solid transparent; border-radius: 12px; padding: 8px; }"
    "#workspace-overview .win-card-container.hovered,"
    "#workspace-overview .win-card-container.keyboard-focused {"
    "  border-color: @theme_selected_bg_color; }"
    "#workspace-overview .win-card { background: transparent; background-image: none;"
    "  border: none; padding: 0; }"
    "#workspace-overview .win-close { background: rgba(0,0,0,0.65); color: #fff;"
    "  border-radius: 12px; min-width: 24px; min-height: 24px; padding: 0;"
    "  border: none; }"
    "#workspace-overview .win-close:hover { background: #e5484d; }"
    "#workspace-overview .win-tag { font-size: 8pt; color: rgba(255,255,255,0.8);"
    "  border: 1px solid rgba(255,255,255,0.4); border-radius: 4px; padding: 0 4px; }"
    "#workspace-overview .info { font-size: 16pt; color: rgba(255,255,255,0.7); }",
    -1, NULL);
  gtk_style_context_add_provider_for_screen (gdk_screen_get_default (),
    GTK_STYLE_PROVIDER (css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref (css);

  overlay = gtk_overlay_new ();
  ov->background = gtk_drawing_area_new ();
  gtk_widget_set_hexpand (ov->background, TRUE);
  gtk_widget_set_vexpand (ov->background, TRUE);
  g_signal_connect (ov->background, "draw", G_CALLBACK (on_background_draw), ov);
  gtk_container_add (GTK_CONTAINER (overlay), ov->background);

  vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 16);
  ov->content = vbox;
  gtk_widget_set_margin_top (vbox, 16);
  gtk_widget_set_hexpand (vbox, TRUE);
  gtk_widget_set_vexpand (vbox, TRUE);
  gtk_overlay_add_overlay (GTK_OVERLAY (overlay), vbox);

  /* Snapshot layer: draws the captured UI with scale / fade / translate. */
  ov->zoom_layer = gtk_drawing_area_new ();
  gtk_widget_set_hexpand (ov->zoom_layer, TRUE);
  gtk_widget_set_vexpand (ov->zoom_layer, TRUE);
  gtk_widget_set_sensitive (ov->zoom_layer, FALSE);
  gtk_widget_set_no_show_all (ov->zoom_layer, TRUE);
  g_signal_connect (ov->zoom_layer, "draw", G_CALLBACK (on_zoom_layer_draw), ov);
  gtk_overlay_add_overlay (GTK_OVERLAY (overlay), ov->zoom_layer);
  gtk_overlay_set_overlay_pass_through (GTK_OVERLAY (overlay), ov->zoom_layer, TRUE);

  gtk_container_add (GTK_CONTAINER (ov->window), overlay);

  ov->strip = workspace_strip_new (on_selected, on_activated, ov);
  if (ov->strip != NULL)
    gtk_box_pack_start (GTK_BOX (vbox), workspace_strip_widget (ov->strip),
                        FALSE, FALSE, 0);

  ov->grid = window_grid_new (on_activated, ov);
  if (ov->grid != NULL)
    {
      gtk_widget_set_margin_bottom (window_grid_widget (ov->grid), 32);
      gtk_box_pack_start (GTK_BOX (vbox), window_grid_widget (ov->grid), TRUE, TRUE, 0);
    }
  else
    gtk_box_pack_start (GTK_BOX (vbox),
                        gtk_label_new ("libwnck could not open the X screen"),
                        TRUE, TRUE, 0);
  if (ov->strip != NULL && ov->grid != NULL)
    {
      workspace_strip_set_preview_func (ov->strip, ov_preview, ov);
      window_grid_set_changed_cb (ov->grid, ov_changed, ov);
    }
  gtk_widget_show_all (overlay);

  g_signal_connect (ov->window, "key-press-event", G_CALLBACK (on_key_press), ov);
  g_signal_connect (ov->window, "button-press-event", G_CALLBACK (on_button_press), ov);
  g_signal_connect (ov->window, "delete-event", G_CALLBACK (on_delete), ov);
  g_signal_connect (gdk_display_get_default (), "monitor-added",
                    G_CALLBACK (on_monitors_changed), ov);
  g_signal_connect (gdk_display_get_default (), "monitor-removed",
                    G_CALLBACK (on_monitors_changed), ov);
  return ov;
}

void
overview_show (Overview *ov, GtkWidget *anchor)
{
  GdkDisplay *display = gtk_widget_get_display (anchor);
  GdkWindow *gw = gtk_widget_get_window (anchor);
  GdkMonitor *mon = gw ? gdk_display_get_monitor_at_window (display, gw)
                       : gdk_display_get_primary_monitor (display);
  gint i, n = gdk_display_get_n_monitors (display), idx = 0;
  gboolean was_visible = gtk_widget_get_visible (ov->window);
  gboolean reduce_motion = !animations_enabled ();

  for (i = 0; i < n; i++)
    if (gdk_display_get_monitor (display, i) == mon)
      idx = i;

  if (ov->strip != NULL)
    {
      GdkRectangle geo;
      gdk_monitor_get_geometry (mon, &geo);
      workspace_strip_set_monitor (ov->strip, idx);
      ov->background_workspace = -1;
      if (ov->grid != NULL)
        {
          window_grid_clear_pending_activate (ov->grid);
          window_grid_set_thumb_width (ov->grid,
                                       CLAMP (geo.width / 6, 200, 380),
                                       geo.width);
        }
      workspace_strip_reset (ov->strip, CLAMP (geo.width / 8, 160, 280));
    }

  /* Fullscreen on the monitor that hosts the panel plugin. */
  gtk_window_fullscreen_on_monitor (GTK_WINDOW (ov->window),
                                    gtk_widget_get_screen (anchor), idx);

  if (reduce_motion)
    {
      cancel_open_idle (ov);
      stop_animation_tick (ov);
      clear_snapshot (ov);
      ov->closing = FALSE;
      ov->visual = anim_visual_rest ();
      gtk_widget_set_opacity (ov->content, 1.0);
      gtk_widget_set_opacity (ov->window, 1.0);
      gtk_window_present (GTK_WINDOW (ov->window));
      gtk_widget_queue_draw (ov->background);
      if (ov->grid != NULL)
        window_grid_set_visible (ov->grid, TRUE);
      return;
    }

  if (!was_visible)
    {
      cancel_open_idle (ov);
      ov->closing = FALSE;
      ov->visual = anim_visual_open_start ();
      gtk_widget_set_opacity (ov->content, 0.0);

      /* Keep the entire overview invisible while preparing its snapshot.
       * This prevents the blurred wallpaper from appearing before the
       * content animation is ready. */
      gtk_widget_set_opacity (ov->window, 0.0);
      gtk_window_present (GTK_WINDOW (ov->window));
      ov->open_idle_id = g_idle_add (begin_open_animation, ov);
      return;
    }

  /* Already on screen: reverse a close, or ignore if settled/opening. */
  if (ov->closing)
    start_animation (ov, FALSE);
}

gboolean
overview_is_visible (Overview *ov)
{
  return gtk_widget_get_visible (ov->window);
}

void
overview_free (Overview *ov)
{
  g_signal_handlers_disconnect_by_data (gdk_display_get_default (), ov);
  cancel_open_idle (ov);
  stop_animation_tick (ov);
  clear_snapshot (ov);
  window_grid_free (ov->grid);
  workspace_strip_free (ov->strip);
  g_clear_pointer (&ov->background_image, cairo_surface_destroy);
  gtk_widget_destroy (ov->window);
  g_free (ov);
}
