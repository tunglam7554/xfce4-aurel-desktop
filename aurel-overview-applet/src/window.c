#include "window.h"
#include "utils.h"
#include "thumbnail.h"
#include "drag_drop.h"

#define GRID_SPACING 20
#define GRID_MARGIN  24
#define WINDOW_FADE_MS 220
#define WINDOW_COLLAPSE_MS 180

struct _WindowGrid {
  GtkWidget          *stack;
  GtkWidget          *scroll;
  GtkWidget          *flow;
  WnckScreen         *screen;
  ThumbCache         *cache;   /* NULL = icon-only previews */
  WindowChangedFunc   changed_cb;
  gpointer            changed_data;
  guint               changed_idle;
  gint                fading_count;
  gint                ws_index;
  gint                thumb_w;
  gint                max_cols;
  gint                cols;
  gint                n_items;
  guint               refresh_idle;
  guint               layout_idle;
  WindowActivatedFunc cb;
  gpointer            data;
  gulong              pending_xid;
  guint32             pending_time;
  gboolean            pending_activate;
};

/* Thumbnails hold the X window id, never a WnckWindow pointer, so a window
 * that disappears while the overview is open is simply looked up as NULL. */
typedef struct {
  WindowGrid *g;
  gulong      xid;
  GtkWidget  *close_btn;
  GtkWidget  *revealer;
  gboolean    close_pressed;
  gboolean    fading_out;
} Thumb;

static void schedule_refresh (WindowGrid *g);

static gboolean
is_listed (WnckWindow *w)
{
  WnckWindowType t = wnck_window_get_window_type (w);
  if (wnck_window_is_skip_tasklist (w))
    return FALSE;
  return t == WNCK_WINDOW_NORMAL || t == WNCK_WINDOW_DIALOG ||
         t == WNCK_WINDOW_UTILITY;
}

/* ---------- thumbnail widget ---------- */

/* Real window content when the cache has a thumbnail, otherwise the
 * application icon (minimized, never-visible or uncapturable windows). */
static gboolean
on_preview_draw (GtkWidget *w, cairo_t *cr, Thumb *t)
{
  gint W = gtk_widget_get_allocated_width (w);
  gint H = gtk_widget_get_allocated_height (w);
  cairo_surface_t *ts = thumb_cache_get (t->g->cache, t->xid);
  WnckWindow *win = wnck_handle_get_window (utils_wnck_handle (), t->xid);

  if (ts != NULL)
    {
      gint iw = cairo_image_surface_get_width (ts);
      gint ih = cairo_image_surface_get_height (ts);
      gint sf = MAX (1, gtk_widget_get_scale_factor (w));   /* HiDPI */
      double s = MIN (1.0, MIN ((double) (W - 8) * sf / iw,
                                (double) (H - 8) * sf / ih)) / sf;

      cairo_save (cr);
      utils_rounded_rect (cr, 3.5, 3.5, W - 7, H - 7, 6);
      cairo_clip (cr);
      cairo_translate (cr, (W - iw * s) / 2.0, (H - ih * s) / 2.0);
      cairo_scale (cr, s, s);
      cairo_set_source_surface (cr, ts, 0, 0);
      cairo_pattern_set_filter (cairo_get_source (cr), CAIRO_FILTER_GOOD);
      cairo_paint (cr);
      cairo_restore (cr);
    }
  else if (win != NULL)
    {
      gint sf = MAX (1, gtk_widget_get_scale_factor (w));
      double size = H * 0.45;
      GdkPixbuf *pb = utils_window_icon (win, (gint) size, sf);

      if (pb != NULL)
        {
          cairo_save (cr);
          cairo_translate (cr, (W - size) / 2.0, (H - size) / 2.0);
          cairo_scale (cr, size / gdk_pixbuf_get_width (pb),
                           size / gdk_pixbuf_get_height (pb));
          gdk_cairo_set_source_pixbuf (cr, pb, 0, 0);
          cairo_paint (cr);
          cairo_restore (cr);
        }
    }
  return TRUE;
}

static void
activate_thumb (Thumb *t, guint32 time)
{
  WindowGrid *g = t->g;
  WnckWindow *w = wnck_handle_get_window (utils_wnck_handle (), t->xid);

  if (w == NULL)
    {
      schedule_refresh (g); /* closed in the meantime */
      return;
    }

  /* Defer wnck activation until the overview close animation finishes,
   * otherwise the real window raises above the overview mid-transition. */
  g->pending_xid = t->xid;
  g->pending_time = time;
  g->pending_activate = TRUE;
  if (g->cb != NULL)
    g->cb (g->data);
}

gboolean
window_grid_run_pending_activate (WindowGrid *g)
{
  WnckWindow *w;
  WnckWorkspace *ws, *cur;
  guint32 time;

  if (g == NULL || !g->pending_activate)
    return FALSE;

  g->pending_activate = FALSE;
  time = g->pending_time;
  w = wnck_handle_get_window (utils_wnck_handle (), g->pending_xid);
  if (w == NULL)
    return FALSE;

  ws = wnck_window_get_workspace (w);   /* NULL for windows on all desktops */
  cur = wnck_screen_get_active_workspace (g->screen);
  if (ws != NULL && ws != cur)
    wnck_workspace_activate (ws, time);
  wnck_window_activate (w, time);       /* also restores minimized windows */
  return TRUE;
}

void
window_grid_clear_pending_activate (WindowGrid *g)
{
  if (g != NULL)
    g->pending_activate = FALSE;
}

/* ---------- context menu ---------- */

typedef struct {
  WindowGrid *g;
  gulong      xid;
} WinCtx;

static WnckWindow *
ctx_window (WinCtx *m)
{
  return wnck_handle_get_window (utils_wnck_handle (), m->xid);  /* NULL if gone */
}

static void
wm_activate (GtkMenuItem *item, WinCtx *m)
{
  Thumb t = { m->g, m->xid, NULL, NULL, FALSE, FALSE };
  (void) item;
  activate_thumb (&t, gtk_get_current_event_time ());
}

static void
wm_minimize (GtkMenuItem *item, WinCtx *m)
{
  WnckWindow *w = ctx_window (m);
  (void) item;
  if (w == NULL)
    return;
  if (wnck_window_is_minimized (w))
    wnck_window_unminimize (w, gtk_get_current_event_time ());
  else
    wnck_window_minimize (w);
}

static void
wm_maximize (GtkMenuItem *item, WinCtx *m)
{
  WnckWindow *w = ctx_window (m);
  (void) item;
  if (w == NULL)
    return;
  if (wnck_window_is_maximized (w))
    wnck_window_unmaximize (w);
  else
    wnck_window_maximize (w);
}

static void
wm_close (GtkMenuItem *item, WinCtx *m)
{
  WnckWindow *w = ctx_window (m);
  (void) item;
  if (w != NULL)
    wnck_window_close (w, gtk_get_current_event_time ());
}

static void
wm_move (GtkMenuItem *item, WinCtx *m)
{
  WnckWindow *w = ctx_window (m);
  gint idx = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (item), "ws-index"));
  WnckWorkspace *ws = wnck_screen_get_workspace (m->g->screen, idx);

  if (w != NULL && ws != NULL)
    wnck_window_move_to_workspace (w, ws);
}

static void
window_menu_popup (Thumb *t, const GdkEvent *ev, GtkWidget *anchor)
{
  WnckWindow *w = wnck_handle_get_window (utils_wnck_handle (), t->xid);
  gint i, n = wnck_screen_get_workspace_count (t->g->screen);
  GtkWidget *menu, *item;
  WinCtx *m;

  if (w == NULL)
    return;
  menu = gtk_menu_new ();
  m = g_new0 (WinCtx, 1);
  m->g = t->g;
  m->xid = t->xid;
  g_object_set_data_full (G_OBJECT (menu), "ctx", m, g_free);

  item = gtk_menu_item_new_with_mnemonic ("_Activate window");
  g_signal_connect (item, "activate", G_CALLBACK (wm_activate), m);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);

  if (n > 1)
    {
      GtkWidget *sub = gtk_menu_new ();

      item = gtk_menu_item_new_with_mnemonic ("_Move to desktop");
      gtk_menu_item_set_submenu (GTK_MENU_ITEM (item), sub);
      gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
      for (i = 0; i < n; i++)
        {
          WnckWorkspace *ws = wnck_screen_get_workspace (t->g->screen, i);
          gchar *label = g_strdup_printf ("%d  %s", i + 1, wnck_workspace_get_name (ws));
          GtkWidget *wi = gtk_menu_item_new_with_label (label);

          g_free (label);
          g_object_set_data (G_OBJECT (wi), "ws-index", GINT_TO_POINTER (i));
          /* Already there (or pinned to all desktops): nothing to move. */
          gtk_widget_set_sensitive (wi, !wnck_window_is_on_workspace (w, ws));
          g_signal_connect (wi, "activate", G_CALLBACK (wm_move), m);
          gtk_menu_shell_append (GTK_MENU_SHELL (sub), wi);
        }
    }

  item = gtk_menu_item_new_with_mnemonic (wnck_window_is_minimized (w)
                                          ? "_Restore" : "Mi_nimize");
  g_signal_connect (item, "activate", G_CALLBACK (wm_minimize), m);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);

  item = gtk_menu_item_new_with_mnemonic (wnck_window_is_maximized (w)
                                          ? "Un_maximize" : "Ma_ximize");
  g_signal_connect (item, "activate", G_CALLBACK (wm_maximize), m);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);

  gtk_menu_shell_append (GTK_MENU_SHELL (menu), gtk_separator_menu_item_new ());

  item = gtk_menu_item_new_with_mnemonic ("_Close window");
  g_signal_connect (item, "activate", G_CALLBACK (wm_close), m);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);

  utils_menu_popup (menu, ev, anchor);
}

/* Activation happens on button RELEASE so that a press can start a drag
 * instead. After a real drag GTK owns the pointer and no release arrives. */
static gboolean
on_thumb_press (GtkWidget *w, GdkEventButton *ev, Thumb *t)
{
  gtk_widget_grab_focus (w);
  if (ev->button == 3 && ev->type == GDK_BUTTON_PRESS)
    window_menu_popup (t, (GdkEvent *) ev, w);
  return TRUE; /* never close the overlay from a press on a card */
}

static gboolean
on_thumb_release (GtkWidget *w, GdkEventButton *ev, Thumb *t)
{
  /* Only a click that ends on the card counts. */
  if (ev->button == 1 && ev->x >= 0 && ev->y >= 0 &&
      ev->x < gtk_widget_get_allocated_width (w) &&
      ev->y < gtk_widget_get_allocated_height (w))
    activate_thumb (t, ev->time);
  return TRUE;
}

static gboolean
on_thumb_key (GtkWidget *w, GdkEventKey *ev, Thumb *t)
{
  if (ev->keyval == GDK_KEY_Return || ev->keyval == GDK_KEY_KP_Enter ||
      ev->keyval == GDK_KEY_space)
    {
      activate_thumb (t, ev->time);
      return TRUE;
    }
  if (ev->keyval == GDK_KEY_Menu ||
      (ev->keyval == GDK_KEY_F10 && (ev->state & GDK_SHIFT_MASK)))
    {
      window_menu_popup (t, NULL, w);
      return TRUE;
    }
  return FALSE;
}

static void
on_thumb_close (GtkButton *button, Thumb *t)
{
  WnckWindow *win = wnck_handle_get_window (utils_wnck_handle (), t->xid);
  (void) button;
  if (win != NULL)
    wnck_window_close (win, gtk_get_current_event_time ());
}

static gboolean
on_thumb_close_press (GtkWidget *button, GdkEventButton *ev, Thumb *t)
{
  (void) button;
  t->close_pressed = ev->button == 1;
  return TRUE;
}

static gboolean
on_thumb_close_release (GtkWidget *button, GdkEventButton *ev, Thumb *t)
{
  gboolean close = t->close_pressed && ev->button == 1 &&
                   ev->x >= 0 && ev->y >= 0 &&
                   ev->x < gtk_widget_get_allocated_width (button) &&
                   ev->y < gtk_widget_get_allocated_height (button);
  t->close_pressed = FALSE;
  if (close)
    on_thumb_close (GTK_BUTTON (button), t);
  return TRUE;
}

static void
set_container_state (GtkWidget *w, const gchar *state, gboolean enabled)
{
  GtkWidget *container = gtk_widget_get_parent (w);
  GtkStyleContext *ctx;

  if (container == NULL)
    return;
  ctx = gtk_widget_get_style_context (container);
  if (enabled)
    gtk_style_context_add_class (ctx, state);
  else
    gtk_style_context_remove_class (ctx, state);
}

static gboolean
on_thumb_enter (GtkWidget *w, GdkEventCrossing *ev, Thumb *t)
{
  (void) ev;
  set_container_state (w, "hovered", TRUE);
  if (t->close_btn != NULL)
    gtk_widget_show (t->close_btn);
  return FALSE;
}

static gboolean
on_thumb_leave (GtkWidget *w, GdkEventCrossing *ev, Thumb *t)
{
  if (ev->detail != GDK_NOTIFY_INFERIOR)
    {
      set_container_state (w, "hovered", FALSE);
      if (t->close_btn != NULL)
        gtk_widget_hide (t->close_btn);
    }
  return FALSE;
}

static gboolean
on_thumb_focus_in (GtkWidget *w, GdkEventFocus *ev, Thumb *t)
{
  (void) ev;
  (void) t;
  set_container_state (w, "keyboard-focused", TRUE);
  return FALSE;
}

static gboolean
on_thumb_focus_out (GtkWidget *w, GdkEventFocus *ev, Thumb *t)
{
  (void) ev;
  (void) t;
  set_container_state (w, "keyboard-focused", FALSE);
  return FALSE;
}

/* Drag image: the cached preview (semi-transparent), centred on the pointer;
 * the app icon if there is no preview yet. */
static void
on_thumb_drag_begin (GtkWidget *w, GdkDragContext *ctx, Thumb *t)
{
  cairo_surface_t *ts = thumb_cache_get (t->g->cache, t->xid);
  WnckWindow *win = wnck_handle_get_window (utils_wnck_handle (), t->xid);
  (void) w;

  if (ts != NULL)
    {
      gint iw = cairo_image_surface_get_width (ts);
      gint ih = cairo_image_surface_get_height (ts);
      double s = MIN (1.0, 220.0 / iw);
      gint dw = MAX (1, (gint) (iw * s)), dh = MAX (1, (gint) (ih * s));
      cairo_surface_t *icon = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, dw, dh);
      cairo_t *cr = cairo_create (icon);

      cairo_scale (cr, s, s);
      cairo_set_source_surface (cr, ts, 0, 0);
      cairo_paint_with_alpha (cr, 0.85);
      cairo_destroy (cr);
      cairo_surface_set_device_offset (icon, -dw / 2.0, -dh / 2.0);
      gtk_drag_set_icon_surface (ctx, icon);
      cairo_surface_destroy (icon);
    }
  else if (win != NULL)
    {
      GdkPixbuf *pb = utils_window_icon (win, 48, 1);
      if (pb != NULL)
        gtk_drag_set_icon_pixbuf (ctx, pb, gdk_pixbuf_get_width (pb) / 2,
                                  gdk_pixbuf_get_height (pb) / 2);
    }
}

/* Live updates of an existing thumbnail (handlers die with the widget). */
static void
on_win_name (WnckWindow *w, gpointer eb)
{
  GtkWidget *label = g_object_get_data (G_OBJECT (eb), "title");
  gtk_label_set_text (GTK_LABEL (label), wnck_window_get_name (w));
  atk_object_set_name (gtk_widget_get_accessible (GTK_WIDGET (eb)),
                       wnck_window_get_name (w));
}

static void
on_win_icon (WnckWindow *w, gpointer eb)
{
  GtkWidget *mini = g_object_get_data (G_OBJECT (eb), "mini");
  GtkWidget *preview = g_object_get_data (G_OBJECT (eb), "preview");
  gtk_image_set_from_pixbuf (GTK_IMAGE (mini),
      utils_window_icon (w, 16, 1));
  gtk_widget_queue_draw (preview);
}

static GtkWidget *
make_thumb (WindowGrid *g, WnckWindow *win)
{
  GtkWidget *eb = gtk_event_box_new ();
  GtkWidget *vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  GtkWidget *revealer = gtk_revealer_new ();
  GtkWidget *preview = gtk_drawing_area_new ();
  GtkWidget *overlay = gtk_overlay_new ();
  GtkWidget *row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *mini = gtk_image_new_from_pixbuf (
      utils_window_icon (win, 16, 1));
  GtkWidget *title = gtk_label_new (wnck_window_get_name (win));
  Thumb *t = g_new0 (Thumb, 1);

  t->g = g;
  t->xid = wnck_window_get_xid (win);
  t->revealer = revealer;
  thumb_cache_track (g->cache, t->xid);
  g_object_set_data_full (G_OBJECT (eb), "thumb", t, g_free);
  g_object_set_data (G_OBJECT (eb), "title", title);
  g_object_set_data (G_OBJECT (eb), "mini", mini);
  g_object_set_data (G_OBJECT (eb), "preview", preview);

  gtk_style_context_add_class (gtk_widget_get_style_context (eb), "win-card");
  gtk_widget_set_can_focus (eb, TRUE);
  gtk_widget_add_events (eb, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK |
                             GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK);

  gtk_widget_set_size_request (preview, g->thumb_w, g->thumb_w * 9 / 16);
  g_signal_connect (preview, "draw", G_CALLBACK (on_preview_draw), t);
  gtk_container_add (GTK_CONTAINER (overlay), preview);

  t->close_btn = gtk_button_new_with_label ("\342\234\225");
  gtk_style_context_add_class (gtk_widget_get_style_context (t->close_btn),
                               "win-close");
  gtk_button_set_relief (GTK_BUTTON (t->close_btn), GTK_RELIEF_NONE);
  gtk_widget_set_halign (t->close_btn, GTK_ALIGN_END);
  gtk_widget_set_valign (t->close_btn, GTK_ALIGN_START);
  gtk_widget_set_margin_top (t->close_btn, 6);
  gtk_widget_set_margin_end (t->close_btn, 6);
  gtk_widget_set_no_show_all (t->close_btn, TRUE);
  atk_object_set_name (gtk_widget_get_accessible (t->close_btn), "Close window");
  gtk_widget_set_tooltip_text (t->close_btn, "Close window");
  g_signal_connect (t->close_btn, "clicked", G_CALLBACK (on_thumb_close), t);
  g_signal_connect (t->close_btn, "button-press-event",
                    G_CALLBACK (on_thumb_close_press), t);
  g_signal_connect (t->close_btn, "button-release-event",
                    G_CALLBACK (on_thumb_close_release), t);
  gtk_overlay_add_overlay (GTK_OVERLAY (overlay), t->close_btn);

  gtk_label_set_ellipsize (GTK_LABEL (title), PANGO_ELLIPSIZE_END);
  gtk_label_set_xalign (GTK_LABEL (title), 0.0);
  gtk_label_set_max_width_chars (GTK_LABEL (title), 1);
  gtk_widget_set_hexpand (title, TRUE);
  gtk_box_pack_start (GTK_BOX (row), mini, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (row), title, TRUE, TRUE, 0);

  gtk_box_pack_start (GTK_BOX (vbox), overlay, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (vbox), row, FALSE, FALSE, 0);
  gtk_widget_set_size_request (vbox, g->thumb_w, -1);
  gtk_revealer_set_transition_type (GTK_REVEALER (revealer),
                                    GTK_REVEALER_TRANSITION_TYPE_SLIDE_LEFT);
  gtk_revealer_set_transition_duration (GTK_REVEALER (revealer),
                                        WINDOW_COLLAPSE_MS);
  gtk_revealer_set_reveal_child (GTK_REVEALER (revealer), TRUE);
  gtk_container_add (GTK_CONTAINER (revealer), vbox);
  gtk_container_add (GTK_CONTAINER (eb), revealer);

  atk_object_set_name (gtk_widget_get_accessible (eb), wnck_window_get_name (win));

  /* The drag source must be attached before our own press handler. */
  drag_drop_source_attach (eb, t->xid);
  g_signal_connect (eb, "drag-begin", G_CALLBACK (on_thumb_drag_begin), t);
  g_signal_connect (eb, "button-press-event", G_CALLBACK (on_thumb_press), t);
  g_signal_connect (eb, "button-release-event", G_CALLBACK (on_thumb_release), t);
  g_signal_connect (eb, "key-press-event", G_CALLBACK (on_thumb_key), t);
  g_signal_connect (eb, "enter-notify-event", G_CALLBACK (on_thumb_enter), t);
  g_signal_connect (eb, "leave-notify-event", G_CALLBACK (on_thumb_leave), t);
  g_signal_connect (eb, "focus-in-event", G_CALLBACK (on_thumb_focus_in), t);
  g_signal_connect (eb, "focus-out-event", G_CALLBACK (on_thumb_focus_out), t);
  g_signal_connect_object (win, "name-changed", G_CALLBACK (on_win_name), eb, 0);
  g_signal_connect_object (win, "icon-changed", G_CALLBACK (on_win_icon), eb, 0);
  return eb;
}

/* ---------- layout: columns follow the available width ---------- */

static gboolean
layout_idle_cb (gpointer data)
{
  WindowGrid *g = data;
  gint cols = MIN (MAX (g->max_cols, 1), g->n_items);

  g->layout_idle = 0;
  if (g->n_items == 0)
    return G_SOURCE_REMOVE;
  if (cols != g->cols)
    {
      g->cols = cols;
    }
  gtk_flow_box_set_max_children_per_line (GTK_FLOW_BOX (g->flow),
                                          MAX (g->max_cols, 1));
  return G_SOURCE_REMOVE;
}

static void
schedule_layout (WindowGrid *g)
{
  if (g->layout_idle == 0)
    g->layout_idle = g_idle_add (layout_idle_cb, g);
}

static void
on_scroll_allocate (GtkWidget *w, GdkRectangle *a, WindowGrid *g)
{
  (void) w; (void) a;
  schedule_layout (g);
}

/* ---------- change notification (workspace card previews) ---------- */

static gboolean
changed_idle_cb (gpointer data)
{
  WindowGrid *g = data;
  g->changed_idle = 0;
  if (g->changed_cb != NULL)
    g->changed_cb (g->changed_data);
  return G_SOURCE_REMOVE;
}

static void
notify_changed (WindowGrid *g)
{
  /* Coalesced, and pointless while the overview is hidden. */
  if (g->changed_cb != NULL && g->changed_idle == 0 && gtk_widget_get_mapped (g->stack))
    g->changed_idle = g_idle_add (changed_idle_cb, g);
}

/* ---------- building ---------- */

static void
refresh (WindowGrid *g)
{
  GList *children = gtk_container_get_children (GTK_CONTAINER (g->flow)), *l;
  GList *stacked;
  WnckWorkspace *ws;

  if (g->fading_count > 0)
    {
      schedule_refresh (g);
      return;
    }

  /* No wnck_screen_force_update() here: libwnck already tracks the state via
   * its signals, and forcing it costs X round trips on every refresh. */
  for (l = children; l; l = l->next)
    gtk_widget_destroy (GTK_WIDGET (l->data));
  g_list_free (children);

  g->n_items = 0;
  g->cols = 0;
  ws = wnck_screen_get_workspace (g->screen, g->ws_index);

  /* Topmost window first. */
  stacked = g_list_reverse (g_list_copy (wnck_screen_get_windows_stacked (g->screen)));
  for (l = stacked; ws != NULL && l; l = l->next)
    {
      WnckWindow *w = l->data;
      GtkWidget *thumb;
      GtkWidget *child;

      if (!is_listed (w) || !wnck_window_is_on_workspace (w, ws))
        continue;
      thumb = make_thumb (g, w);
      gtk_flow_box_insert (GTK_FLOW_BOX (g->flow), thumb, -1);
      /* The FlowBox wrapper must not be a second tab stop. */
      child = gtk_widget_get_parent (thumb);
      gtk_widget_set_can_focus (child, FALSE);
      gtk_style_context_add_class (gtk_widget_get_style_context (child),
                                   "win-card-container");
      g->n_items++;
    }
  g_list_free (stacked);

  gtk_widget_show_all (g->flow);
  gtk_stack_set_visible_child_name (GTK_STACK (g->stack),
                                    g->n_items > 0 ? "grid" : "empty");
  g->cols = g->n_items > 0 ? MIN (MAX (g->max_cols, 1), g->n_items) : 0;
  gtk_flow_box_set_max_children_per_line (GTK_FLOW_BOX (g->flow),
                                          MAX (g->max_cols, 1));
  schedule_layout (g);
  notify_changed (g);
}

static gboolean
refresh_idle_cb (gpointer data)
{
  WindowGrid *g = data;
  g->refresh_idle = 0;
  if (g->fading_count > 0)
    {
      g->refresh_idle = g_timeout_add (50, refresh_idle_cb, g);
      return G_SOURCE_REMOVE;
    }
  /* Never destroy the card being dragged: retry shortly after the drop. */
  if (drag_drop_is_active ())
    {
      g->refresh_idle = g_timeout_add (200, refresh_idle_cb, g);
      return G_SOURCE_REMOVE;
    }
  /* Nothing to do while the overview is hidden; it refreshes when shown. */
  if (gtk_widget_get_mapped (g->stack))
    refresh (g);
  return G_SOURCE_REMOVE;
}

static void
schedule_refresh (WindowGrid *g)
{
  if (g->refresh_idle == 0)
    g->refresh_idle = g_idle_add (refresh_idle_cb, g);
}

/* ---------- libwnck signals ---------- */

static void
on_win_workspace (WnckWindow *w, WindowGrid *g)
{
  (void) w;
  schedule_refresh (g);
}

static void
on_win_state (WnckWindow *w, WnckWindowState changed, WnckWindowState now,
              WindowGrid *g)
{
  (void) w; (void) now;
  if (changed & WNCK_WINDOW_STATE_MINIMIZED)
    schedule_refresh (g);
}

typedef struct {
  WindowGrid *g;
  gulong    xid;
  gboolean  found;
} FadeTarget;

typedef struct {
  WindowGrid *g;
  GtkWidget  *revealer;
  gint64      start_time;
  gboolean    collapsing;
} FadeAnimation;

static gboolean
fade_card_tick (GtkWidget *widget, GdkFrameClock *clock, gpointer data)
{
  FadeAnimation *animation = data;
  WindowGrid *g = animation->g;
  gint64 now = gdk_frame_clock_get_frame_time (clock);
  double progress, eased;
  gint duration = animation->collapsing ? WINDOW_COLLAPSE_MS : WINDOW_FADE_MS;

  if (animation->start_time == 0)
    animation->start_time = now;
  progress = MIN (1.0, (now - animation->start_time) /
                       (duration * 1000.0));

  if (!animation->collapsing)
    {
      eased = progress * progress * (3.0 - 2.0 * progress);
      gtk_widget_set_opacity (widget, 1.0 - eased);
      if (progress >= 1.0)
        {
          animation->collapsing = TRUE;
          animation->start_time = now;
          gtk_revealer_set_reveal_child (GTK_REVEALER (animation->revealer), FALSE);
        }
      return G_SOURCE_CONTINUE;
    }

  if (progress < 1.0)
    return G_SOURCE_CONTINUE;

  if (gtk_widget_get_parent (widget) != NULL)
    gtk_widget_destroy (widget);
  g->n_items = MAX (0, g->n_items - 1);
  g->fading_count--;
  if (g->n_items == 0)
    gtk_stack_set_visible_child_name (GTK_STACK (g->stack), "empty");
  else
    schedule_layout (g);
  notify_changed (g);
  return G_SOURCE_REMOVE;
}

static void
fade_thumb_if_match (GtkWidget *wrapper, gpointer data)
{
  FadeTarget *target = data;
  GtkWidget *eb = gtk_bin_get_child (GTK_BIN (wrapper));
  Thumb *t = eb ? g_object_get_data (G_OBJECT (eb), "thumb") : NULL;

  if (t != NULL && t->xid == target->xid && !t->fading_out)
    {
      FadeAnimation *animation = g_new0 (FadeAnimation, 1);
      t->fading_out = TRUE;
      gtk_widget_set_sensitive (wrapper, FALSE);
      animation->g = target->g;
      animation->revealer = t->revealer;
      target->g->fading_count++;
      gtk_widget_add_tick_callback (wrapper, fade_card_tick, animation, g_free);
      target->found = TRUE;
    }
}

static void
on_win_geometry (WnckWindow *w, WindowGrid *g)
{
  (void) w;
  notify_changed (g);
}

static void
watch_window (WindowGrid *g, WnckWindow *w)
{
  g_signal_connect (w, "workspace-changed", G_CALLBACK (on_win_workspace), g);
  g_signal_connect (w, "state-changed", G_CALLBACK (on_win_state), g);
  g_signal_connect (w, "geometry-changed", G_CALLBACK (on_win_geometry), g);
}

static gboolean is_listed (WnckWindow *w);

static void
on_window_opened (WnckScreen *s, WnckWindow *w, WindowGrid *g)
{
  (void) s;
  watch_window (g, w);
  if (is_listed (w))
    thumb_cache_track (g->cache, wnck_window_get_xid (w));
  schedule_refresh (g);
}

static void
on_window_closed (WnckScreen *s, WnckWindow *w, WindowGrid *g)
{
  FadeTarget target = { g, wnck_window_get_xid (w), FALSE };
  (void) s;

  thumb_cache_untrack (g->cache, target.xid);
  if (gtk_widget_get_mapped (g->stack))
    gtk_container_foreach (GTK_CONTAINER (g->flow), fade_thumb_if_match, &target);
  if (!target.found)
    schedule_refresh (g);
}

/* A thumbnail was refreshed: redraw just the card that shows it. */
static void
redraw_if_match (GtkWidget *wrapper, gpointer user)
{
  gulong *xid = user;
  GtkWidget *eb = gtk_bin_get_child (GTK_BIN (wrapper));
  Thumb *t = eb ? g_object_get_data (G_OBJECT (eb), "thumb") : NULL;

  if (t != NULL && t->xid == *xid)
    gtk_widget_queue_draw (g_object_get_data (G_OBJECT (eb), "preview"));
}

static void
on_thumb_updated (gulong xid, gpointer data)
{
  WindowGrid *g = data;
  if (g->flow != NULL)
    gtk_container_foreach (GTK_CONTAINER (g->flow), redraw_if_match, &xid);
  notify_changed (g);
}

/* ---------- public API ---------- */

WindowGrid *
window_grid_new (WindowActivatedFunc cb, gpointer data)
{
  WindowGrid *g = g_new0 (WindowGrid, 1);
  GtkWidget *empty;
  GList *l;

  g->screen = wnck_handle_get_default_screen (utils_wnck_handle ());
  if (g->screen == NULL)
    {
      g_free (g);
      return NULL;
    }
  wnck_screen_force_update (g->screen);
  g->cb = cb;
  g->data = data;
  g->thumb_w = 260;
  g->cache = thumb_cache_new (on_thumb_updated, g);

  g->flow = gtk_flow_box_new ();
  gtk_flow_box_set_selection_mode (GTK_FLOW_BOX (g->flow), GTK_SELECTION_NONE);
  gtk_flow_box_set_homogeneous (GTK_FLOW_BOX (g->flow), TRUE);
  gtk_flow_box_set_column_spacing (GTK_FLOW_BOX (g->flow), GRID_SPACING);
  gtk_flow_box_set_row_spacing (GTK_FLOW_BOX (g->flow), GRID_SPACING);
  gtk_flow_box_set_min_children_per_line (GTK_FLOW_BOX (g->flow), 1);
  gtk_flow_box_set_max_children_per_line (GTK_FLOW_BOX (g->flow), 1);
  gtk_widget_set_halign (g->flow, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (g->flow, GTK_ALIGN_START);
  gtk_container_set_border_width (GTK_CONTAINER (g->flow), GRID_MARGIN);

  g->scroll = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (g->scroll),
                                  GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (g->scroll), GTK_SHADOW_NONE);
  gtk_container_add (GTK_CONTAINER (g->scroll), g->flow);
  /* Keyboard focus scrolls the grid. */
  gtk_container_set_focus_vadjustment (GTK_CONTAINER (g->flow),
      gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (g->scroll)));
  g_signal_connect (g->scroll, "size-allocate", G_CALLBACK (on_scroll_allocate), g);

  empty = gtk_label_new ("No windows on this desktop");
  gtk_style_context_add_class (gtk_widget_get_style_context (empty), "info");

  g->stack = gtk_stack_new ();
  gtk_stack_add_named (GTK_STACK (g->stack), g->scroll, "grid");
  gtk_stack_add_named (GTK_STACK (g->stack), empty, "empty");
  gtk_stack_set_visible_child_name (GTK_STACK (g->stack), "empty");

  for (l = wnck_screen_get_windows (g->screen); l; l = l->next)
    {
      watch_window (g, l->data);
      if (is_listed (l->data))
        thumb_cache_track (g->cache, wnck_window_get_xid (l->data));
    }
  g_signal_connect (g->screen, "window-opened", G_CALLBACK (on_window_opened), g);
  g_signal_connect (g->screen, "window-closed", G_CALLBACK (on_window_closed), g);
  return g;
}

GtkWidget *
window_grid_widget (WindowGrid *g)
{
  return g->stack;
}

void
window_grid_set_thumb_width (WindowGrid *g, gint width, gint viewport_width)
{
  gint sf = MAX (1, gtk_widget_get_scale_factor (g->scroll));   /* HiDPI */
  gint avail = MAX (0, viewport_width - 2 * GRID_MARGIN);

  g->thumb_w = width;
  gtk_widget_set_size_request (g->scroll, viewport_width, -1);
  g->max_cols = MAX (1, (avail + GRID_SPACING) / (width + GRID_SPACING));
  g->cols = g->n_items > 0 ? MIN (g->max_cols, g->n_items) : 0;
  gtk_flow_box_set_max_children_per_line (GTK_FLOW_BOX (g->flow), g->max_cols);
  if (g->cache != NULL)
    thumb_cache_set_target (g->cache, width * sf, width * 9 / 16 * sf);
}

void
window_grid_set_visible (WindowGrid *g, gboolean visible)
{
  if (g->cache != NULL)
    thumb_cache_set_visible (g->cache, visible);
}

void
window_grid_show_workspace (WindowGrid *g, WnckWorkspace *ws)
{
  g->ws_index = wnck_workspace_get_number (ws);
  refresh (g);
}

void
window_grid_set_changed_cb (WindowGrid *g, WindowChangedFunc cb, gpointer data)
{
  g->changed_cb = cb;
  g->changed_data = data;
}

gboolean
window_grid_draw_workspace (WindowGrid *g, cairo_t *cr, gint ws_index, gint W, gint H)
{
  WnckWorkspace *ws = wnck_screen_get_workspace (g->screen, ws_index);
  gint sw = wnck_screen_get_width (g->screen), sh = wnck_screen_get_height (g->screen);
  gboolean any = FALSE;
  double s, ox, oy;
  GList *l;

  if (ws == NULL || sw <= 0 || sh <= 0)
    return FALSE;
  s = MIN ((double) (W - 8) / sw, (double) (H - 8) / sh);
  ox = (W - sw * s) / 2.0;
  oy = (H - sh * s) / 2.0;

  /* Stacking order: bottom to top, so upper windows cover lower ones. */
  for (l = wnck_screen_get_windows_stacked (g->screen); l; l = l->next)
    {
      WnckWindow *w = l->data;
      cairo_surface_t *ts;
      gint x, y, ww, wh;
      double rx, ry, rw, rh;

      if (!is_listed (w) || wnck_window_is_minimized (w) ||
          !wnck_window_is_on_workspace (w, ws))
        continue;
      wnck_window_get_geometry (w, &x, &y, &ww, &wh);
      rx = ox + x * s;
      ry = oy + y * s;
      rw = MAX (ww * s, 3);
      rh = MAX (wh * s, 3);

      cairo_save (cr);
      cairo_rectangle (cr, rx, ry, rw, rh);
      cairo_clip (cr);
      ts = thumb_cache_get (g->cache, wnck_window_get_xid (w));
      if (ts != NULL)
        {
          cairo_translate (cr, rx, ry);
          cairo_scale (cr, rw / cairo_image_surface_get_width (ts),
                           rh / cairo_image_surface_get_height (ts));
          cairo_set_source_surface (cr, ts, 0, 0);
          cairo_pattern_set_filter (cairo_get_source (cr), CAIRO_FILTER_GOOD);
          cairo_paint (cr);
        }
      else
        {
          cairo_set_source_rgba (cr, 1, 1, 1, 0.22);
          cairo_paint (cr);
        }
      cairo_restore (cr);

      cairo_rectangle (cr, rx + 0.5, ry + 0.5, rw - 1, rh - 1);
      cairo_set_source_rgba (cr, 1, 1, 1, 0.55);
      cairo_set_line_width (cr, 1);
      cairo_stroke (cr);
      any = TRUE;
    }
  return any;
}

static GtkWidget *
focus_widget (WindowGrid *g)
{
  GtkWidget *top = gtk_widget_get_toplevel (g->stack);
  return GTK_IS_WINDOW (top) ? gtk_window_get_focus (GTK_WINDOW (top)) : NULL;
}

gboolean
window_grid_has_focus (WindowGrid *g)
{
  GtkWidget *f = focus_widget (g);
  return f != NULL && gtk_widget_is_ancestor (f, g->scroll);
}

gboolean
window_grid_focus_first (WindowGrid *g)
{
  GList *items = gtk_container_get_children (GTK_CONTAINER (g->flow));
  gboolean ok = items != NULL;

  if (ok)
    gtk_widget_grab_focus (gtk_bin_get_child (GTK_BIN (items->data)));
  g_list_free (items);
  return ok;
}

gboolean
window_grid_navigate (WindowGrid *g, GtkDirectionType dir)
{
  GtkWidget *focus = focus_widget (g);
  GList *items = gtk_container_get_children (GTK_CONTAINER (g->flow)), *l;
  gint i, n = g_list_length (items), cur = -1, next = 0, cols = MAX (1, g->cols);
  gboolean handled = TRUE;

  for (l = items, i = 0; l; l = l->next, i++)
    if (gtk_bin_get_child (GTK_BIN (l->data)) == focus)
      cur = i;

  if (cur >= 0)
    switch (dir)
      {
      case GTK_DIR_LEFT:
        next = (cur % cols > 0) ? cur - 1 : cur;
        break;
      case GTK_DIR_RIGHT:
        next = (cur % cols < cols - 1 && cur + 1 < n) ? cur + 1 : cur;
        break;
      case GTK_DIR_UP:
        if (cur / cols == 0)
          {
            handled = FALSE;           /* leave the grid: go to the strip */
            next = cur;
          }
        else
          next = cur - cols;
        break;
      case GTK_DIR_DOWN:
        if (cur + cols < n)
          next = cur + cols;
        else
          next = (cur / cols < (n - 1) / cols) ? n - 1 : cur;  /* short last row */
        break;
      default:
        next = cur;
        handled = FALSE;
        break;
      }

  if (n > 0 && next >= 0 && next < n)
    gtk_widget_grab_focus (gtk_bin_get_child (GTK_BIN (g_list_nth_data (items, next))));
  g_list_free (items);
  return handled;
}

void
window_grid_free (WindowGrid *g)
{
  GList *l;

  if (g == NULL)
    return;
  if (g->refresh_idle)
    g_source_remove (g->refresh_idle);
  if (g->layout_idle)
    g_source_remove (g->layout_idle);
  if (g->changed_idle)
    g_source_remove (g->changed_idle);
  thumb_cache_free (g->cache);
  g_signal_handlers_disconnect_by_data (g->screen, g);
  for (l = wnck_screen_get_windows (g->screen); l; l = l->next)
    g_signal_handlers_disconnect_by_data (l->data, g);
  g_free (g);
}
