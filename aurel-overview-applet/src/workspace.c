#include "workspace.h"
#include "utils.h"
#include "drag_drop.h"
#include <gdk/gdkx.h>
#include <math.h>
#include <string.h>
#include <xfconf/xfconf.h>

#define NAMES_PROP "/general/workspace_names"

#define CARD_SPACING 16
#define CARD_SLIDE_MS 360

struct _WorkspaceStrip {
  WnckScreen            *screen;
  GtkWidget             *scroll;
  GtkWidget             *box;
  gint                   selected;
  gint                   card_w;
  guint                  idle_id;
  gboolean               select_new;
  guint                  delete_animation_id;
  guint                  delete_verify_id;
  gint                   pending_delete_index;
  gint                   pending_delete_count;
  gboolean               deleting;
  gulong                 pending_window_xid;
  WorkspaceSelectedFunc  sel_cb;
  WorkspaceActivatedFunc act_cb;
  gpointer               data;
  XfconfChannel         *chan;      /* xfwm4 channel, NULL if unavailable */
  XfconfChannel         *desktop_chan;
  gboolean               xfconf_up;
  gint                   monitor;
  WorkspacePreviewFunc   preview_fn;
  gpointer               preview_data;
  GHashTable            *wp_cache;     /* "dim|path" -> cairo_surface_t (owned) */
  gboolean               built;        /* cards match built_count/card_w */
  gint                   built_count;
};

typedef struct {
  WorkspaceStrip *strip;
  gint            index;      /* -1 = "New Workspace" tile */
  GtkWidget      *shell;
  GtkWidget      *name;
  GtkWidget      *surface;
  GtkWidget      *close_btn;
  GtkWidget      *revealer;
  GtkWidget      *width_revealer;
  cairo_surface_t *wallpaper;        /* own reference, reduced size */
  gboolean        wallpaper_loaded;
} Card;

static void schedule_rebuild (WorkspaceStrip *s);
static void rebuild          (WorkspaceStrip *s);
static void request_rename   (WorkspaceStrip *s, gint index);
static void request_delete   (WorkspaceStrip *s, gint index);
static void card_menu_popup  (Card *c, const GdkEvent *ev, GtkWidget *anchor);
static void finish_workspace_delete (WorkspaceStrip *s);
static gboolean delete_verify_cb (gpointer data);
static void select_index (WorkspaceStrip *s, gint index);

static void
card_free (gpointer data)
{
  Card *c = data;
  g_clear_pointer (&c->wallpaper, cairo_surface_destroy);
  g_free (c);
}

typedef struct {
  gint64   start_time;
  gboolean fade_in;
} CardOpacityAnimation;

static gboolean
card_opacity_tick (GtkWidget *widget, GdkFrameClock *clock, gpointer data)
{
  CardOpacityAnimation *animation = data;
  gint64 now = gdk_frame_clock_get_frame_time (clock);
  double progress, eased;

  if (animation->start_time == 0)
    animation->start_time = now;
  progress = MIN (1.0, (now - animation->start_time) /
                       (CARD_SLIDE_MS * 1000.0));
  eased = progress * progress * (3.0 - 2.0 * progress);
  gtk_widget_set_opacity (widget, animation->fade_in ? eased : 1.0 - eased);
  return progress < 1.0 ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

static void
animate_card_opacity (GtkWidget *widget, gboolean fade_in)
{
  CardOpacityAnimation *animation = g_new0 (CardOpacityAnimation, 1);
  animation->fade_in = fade_in;
  gtk_widget_add_tick_callback (widget, card_opacity_tick, animation, g_free);
}

static gchar *
find_wallpaper_path (WorkspaceStrip *s, gint index)
{
  gint screen = GDK_SCREEN_XNUMBER (gdk_screen_get_default ());
  const gint wallpaper_workspace = 0;
  gchar *base, *property = NULL, *path = NULL;
  const gchar *suffixes[] = { "last-image", "image-path", NULL };
  gint i;

  if (s->desktop_chan == NULL || index < 0)
    return NULL;

  /* XFCE stores the active connector wallpaper under workspace0. Use that
   * path for every overview workspace so they all show the same desktop
   * wallpaper, regardless of the overview workspace being previewed. */
  {
    gchar *screen_base = g_strdup_printf ("/backdrop/screen%d", screen);
    GHashTable *props = xfconf_channel_get_properties (s->desktop_chan, screen_base);
    const gchar *workspace_suffixes[] = { "last-image", "image-path", NULL };
    gint suffix_index;

    for (suffix_index = 0; props != NULL &&
         workspace_suffixes[suffix_index] != NULL && path == NULL; suffix_index++)
      {
        gchar *workspace_suffix = g_strdup_printf ("/workspace%d/%s", wallpaper_workspace,
                                                    workspace_suffixes[suffix_index]);
        GHashTableIter iter;
        gpointer key;

        g_hash_table_iter_init (&iter, props);
        while (g_hash_table_iter_next (&iter, &key, NULL))
          {
            const gchar *candidate = key;
            if (g_str_has_prefix (candidate, screen_base) &&
                strstr (candidate, "/monitor") != NULL &&
                g_str_has_suffix (candidate, workspace_suffix))
              {
                path = xfconf_channel_get_string (s->desktop_chan, candidate, NULL);
                if (path != NULL && *path != '\0')
                  break;
                g_clear_pointer (&path, g_free);
              }
          }
        g_free (workspace_suffix);
      }
    if (props != NULL)
      g_hash_table_unref (props);
    g_free (screen_base);
  }
  if (path != NULL)
    return path;

  base = g_strdup_printf ("/backdrop/screen%d/monitor%d/workspace%d",
                          screen, s->monitor, wallpaper_workspace);
  for (i = 0; suffixes[i] != NULL && path == NULL; i++)
    {
      g_free (property);
      property = g_build_filename (base, suffixes[i], NULL);
      if (xfconf_channel_has_property (s->desktop_chan, property))
        {
          path = xfconf_channel_get_string (s->desktop_chan, property, NULL);
          if (path != NULL && *path == '\0')
            g_clear_pointer (&path, g_free);
        }
    }

  g_free (base);
  if (path == NULL || *path == '\0')
    {
      gchar *monitor_base = g_strdup_printf ("/backdrop/screen%d/monitor%d",
                                             screen, s->monitor);
      for (i = 1; i >= 0 && path == NULL; i--)
        {
          g_free (property);
          property = g_build_filename (monitor_base, suffixes[i], NULL);
          if (xfconf_channel_has_property (s->desktop_chan, property))
            {
              path = xfconf_channel_get_string (s->desktop_chan, property, NULL);
              if (path != NULL && *path == '\0')
                g_clear_pointer (&path, g_free);
            }
        }
      g_free (monitor_base);
    }
  g_free (property);

  if (path != NULL && *path == '\0')
    g_clear_pointer (&path, g_free);
  return path;
}

/* Decode a wallpaper ONCE, straight to a small size (JPEG/PNG loaders can
 * decode at reduced size), and keep it as an opaque cairo image surface.
 * Cards and the blurred backdrop then draw from this tiny cached surface
 * instead of re-decoding a full-resolution file on every open / redraw. */
static cairo_surface_t *
wallpaper_surface_for_path (WorkspaceStrip *s, const gchar *path, gint dim)
{
  gchar *key = g_strdup_printf ("%d|%s", dim, path);
  gpointer found = NULL;
  cairo_surface_t *surf;

  if (g_hash_table_lookup_extended (s->wp_cache, key, NULL, &found))
    {
      g_free (key);
      return found;   /* may be NULL: a previous decode failed, don't retry */
    }

  {
    GError *err = NULL;
    GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale (path, dim, dim, TRUE, &err);

    if (pb == NULL)
      {
        g_warning ("workspace-overview: cannot load desktop wallpaper '%s': %s",
                   path, err != NULL ? err->message : "unknown image error");
        g_clear_error (&err);
        surf = NULL;
      }
    else
      {
        gint w = gdk_pixbuf_get_width (pb), h = gdk_pixbuf_get_height (pb);
        cairo_t *cr;

        surf = cairo_image_surface_create (CAIRO_FORMAT_RGB24, w, h);
        cr = cairo_create (surf);
        cairo_set_source_rgb (cr, 0, 0, 0);
        cairo_paint (cr);
        gdk_cairo_set_source_pixbuf (cr, pb, 0, 0);
        cairo_paint (cr);
        cairo_destroy (cr);
        g_object_unref (pb);
      }
  }

  if (g_hash_table_size (s->wp_cache) >= 24)   /* slideshow: keep it bounded */
    g_hash_table_remove_all (s->wp_cache);
  g_hash_table_insert (s->wp_cache, key, surf);
  return surf;
}

cairo_surface_t *
workspace_strip_wallpaper (WorkspaceStrip *s, gint index, gint max_dim)
{
  gchar *path;
  cairo_surface_t *surf;

  if (s == NULL || s->wp_cache == NULL)
    return NULL;
  path = find_wallpaper_path (s, index);
  if (path == NULL)
    return NULL;
  surf = wallpaper_surface_for_path (s, path, CLAMP (max_dim, 16, 2048));
  g_free (path);
  return surf;
}

static void
draw_wallpaper (Card *c, GtkWidget *widget, cairo_t *cr, gint width, gint height)
{
  cairo_surface_t *surf;
  gint pw, ph;
  double scale, dw, dh;

  if (!c->wallpaper_loaded)
    {
      /* 2x the card size keeps downscaling smooth without holding a big image. */
      gint sf = MAX (1, gtk_widget_get_scale_factor (widget));
      cairo_surface_t *cached = workspace_strip_wallpaper (c->strip, c->index,
                                  MAX (width, height) * sf * 2);

      c->wallpaper = cached != NULL ? cairo_surface_reference (cached) : NULL;
      c->wallpaper_loaded = TRUE;
    }
  surf = c->wallpaper;
  if (surf == NULL)
    return;

  pw = cairo_image_surface_get_width (surf);
  ph = cairo_image_surface_get_height (surf);
  scale = MAX ((double) width / pw, (double) height / ph);
  dw = pw * scale;
  dh = ph * scale;

  cairo_save (cr);
  utils_rounded_rect (cr, 1, 1, width - 2, height - 2, 7);
  cairo_clip (cr);
  cairo_translate (cr, (width - dw) / 2.0, (height - dh) / 2.0);
  cairo_scale (cr, scale, scale);
  cairo_set_source_surface (cr, surf, 0, 0);
  cairo_pattern_set_filter (cairo_get_source (cr), CAIRO_FILTER_GOOD);
  cairo_pattern_set_extend (cairo_get_source (cr), CAIRO_EXTEND_PAD);
  cairo_paint (cr);
  cairo_restore (cr);
}

static void
invalidate_card_wallpapers (WorkspaceStrip *s)
{
  GList *children = gtk_container_get_children (GTK_CONTAINER (s->box)), *l;

  for (l = children; l != NULL; l = l->next)
    {
      Card *c = g_object_get_data (G_OBJECT (l->data), "card");
      if (c != NULL)
        {
          g_clear_pointer (&c->wallpaper, cairo_surface_destroy);
          c->wallpaper_loaded = FALSE;
          gtk_widget_queue_draw (c->surface);
        }
    }
  g_list_free (children);
}

static void
on_backdrop_changed (XfconfChannel *channel, const gchar *property,
                     const GValue *value, WorkspaceStrip *s)
{
  (void) channel;
  (void) property;
  (void) value;

  /* Cards drop their reference first, then the decoded images are flushed. */
  invalidate_card_wallpapers (s);
  g_hash_table_remove_all (s->wp_cache);
  select_index (s, s->selected);
}

/* ---------- drawing ---------- */

/* Desktop wallpaper and open windows, with a number for empty desktops. */
static gboolean
on_preview_draw (GtkWidget *w, cairo_t *cr, gpointer data)
{
  Card *c = data;
  gint index = c->index;
  gint W = gtk_widget_get_allocated_width (w);
  gint H = gtk_widget_get_allocated_height (w);
  gboolean drew = FALSE;

  utils_rounded_rect (cr, 0.5, 0.5, W - 1, H - 1, 8);
  cairo_set_source_rgba (cr, 1, 1, 1, index < 0 ? 0.04 : 0.10);
  cairo_fill_preserve (cr);

  if (index >= 0)
    draw_wallpaper (c, w, cr, W, H);

  /* Miniature of the desktop's real windows (from the window grid). */
  if (index >= 0 && c->strip->preview_fn != NULL)
    {
      cairo_save (cr);
      utils_rounded_rect (cr, 1, 1, W - 2, H - 2, 7);
      cairo_clip (cr);
      drew = c->strip->preview_fn (cr, index, W, H, c->strip->preview_data);
      cairo_restore (cr);
    }

  if (index >= 0 && index != c->strip->selected)
    {
      cairo_save (cr);
      utils_rounded_rect (cr, 1, 1, W - 2, H - 2, 7);
      cairo_clip (cr);
      cairo_set_source_rgba (cr, 0, 0, 0, 0.5);
      cairo_paint (cr);
      cairo_restore (cr);
    }

  /* Empty desktop (or no preview source): big number / "+" placeholder. */
  if (!drew)
    {
      gchar *text = index < 0 ? g_strdup ("+") : g_strdup_printf ("%d", index + 1);
      PangoLayout *layout = gtk_widget_create_pango_layout (w, text);
      PangoFontDescription *fd = pango_font_description_from_string ("Sans Bold");
      gint tw, th;

      pango_font_description_set_absolute_size (fd, H * 0.4 * PANGO_SCALE);
      pango_layout_set_font_description (layout, fd);
      pango_layout_get_pixel_size (layout, &tw, &th);
      cairo_set_source_rgba (cr, 1, 1, 1, 0.55);
      cairo_move_to (cr, (W - tw) / 2.0, (H - th) / 2.0);
      pango_cairo_show_layout (cr, layout);
      pango_font_description_free (fd);
      g_object_unref (layout);
      g_free (text);
    }

  utils_rounded_rect (cr, 0.5, 0.5, W - 1, H - 1, 8);
  cairo_set_source_rgba (cr, 1, 1, 1, 0.25);
  cairo_set_line_width (cr, 1);
  cairo_stroke (cr);

  return TRUE;
}

/* ---------- state helpers ---------- */

static void
update_card_style (GtkWidget *child, gpointer user)
{
  WorkspaceStrip *s = user;
  Card *c = g_object_get_data (G_OBJECT (child), "card");
  GtkStyleContext *ctx, *name_ctx;

  if (c == NULL)
    return;
  ctx = gtk_widget_get_style_context (c->surface);
  name_ctx = gtk_widget_get_style_context (c->name);
  if (c->index == s->selected)
    {
      gtk_style_context_add_class (ctx, "selected");
      gtk_style_context_add_class (name_ctx, "selected");
    }
  else
    {
      gtk_style_context_remove_class (ctx, "selected");
      gtk_style_context_remove_class (name_ctx, "selected");
    }
}

static void
update_styles (WorkspaceStrip *s)
{
  gtk_container_foreach (GTK_CONTAINER (s->box), update_card_style, s);
}

static void
select_index (WorkspaceStrip *s, gint index)
{
  WnckWorkspace *ws = wnck_screen_get_workspace (s->screen, index);
  if (ws == NULL)
    return;
  s->selected = index;
  update_styles (s);
  workspace_strip_queue_redraw (s);
  if (s->sel_cb)
    s->sel_cb (ws, s->data);
}

/* ---------- card events ---------- */

static gboolean
on_card_press (GtkWidget *w, GdkEventButton *ev, Card *c)
{
  WorkspaceStrip *s = c->strip;
  WnckWorkspace *ws;

  gtk_widget_grab_focus (w);
  if (ev->button == 3 && ev->type == GDK_BUTTON_PRESS)
    card_menu_popup (c, (GdkEvent *) ev, w);
  if (ev->button != 1)
    return TRUE; /* never close the overlay on other buttons */

  ws = wnck_screen_get_workspace (s->screen, c->index);
  if (ev->type == GDK_BUTTON_PRESS)
    {
      select_index (s, c->index);
    }
  else if (ev->type == GDK_2BUTTON_PRESS && ws != NULL)
    {
      /* Activation runs in overview finish_hide after the close animation. */
      select_index (s, c->index);
      if (s->act_cb)
        s->act_cb (s->data);
    }
  return TRUE;
}

static void
create_workspace (WorkspaceStrip *s)
{
  /* Ask the window manager for one more real desktop; the card appears
   * when libwnck reports "workspace-created". */
  s->select_new = TRUE;
  wnck_screen_change_workspace_count (s->screen,
      wnck_screen_get_workspace_count (s->screen) + 1);
}

static gboolean
on_tile_press (GtkWidget *w, GdkEventButton *ev, Card *c)
{
  gtk_widget_grab_focus (w);
  if (ev->button == 1 && ev->type == GDK_BUTTON_PRESS)
    create_workspace (c->strip);
  return TRUE;
}

static gboolean
on_tile_key (GtkWidget *w, GdkEventKey *ev, Card *c)
{
  (void) w;
  if (ev->keyval == GDK_KEY_Return || ev->keyval == GDK_KEY_KP_Enter ||
      ev->keyval == GDK_KEY_space)
    {
      create_workspace (c->strip);
      return TRUE;
    }
  return FALSE;
}

static void
on_name_changed (WnckWorkspace *ws, gpointer card_widget)
{
  Card *c = g_object_get_data (G_OBJECT (card_widget), "card");
  if (c != NULL && c->name != NULL)
    {
      const gchar *name = wnck_workspace_get_name (ws);
      gtk_label_set_text (GTK_LABEL (c->name), name);
      atk_object_set_name (gtk_widget_get_accessible (c->surface), name);
      if (c->close_btn != NULL)
        {
          gchar *label = g_strdup_printf ("Delete %s", name);
          atk_object_set_name (gtk_widget_get_accessible (c->close_btn), label);
          gtk_widget_set_tooltip_text (c->close_btn, label);
          g_free (label);
        }
    }
}

/* ---------- workspace names (xfconf) ----------
 * XFCE stores desktop names in xfconf (xfwm4: /general/workspace_names) and
 * xfwm4 publishes them as _NET_DESKTOP_NAMES, which libwnck reports back via
 * "name-changed". That is the same path XFCE's own Settings uses, so renaming
 * is only offered when the xfconf channel is available. */

static gboolean
names_store (WorkspaceStrip *s, GPtrArray *a)
{
  gboolean ok;
  if (a->len == 0)
    return xfconf_channel_reset_property (s->chan, NAMES_PROP, FALSE), TRUE;
  g_ptr_array_add (a, NULL);
  ok = xfconf_channel_set_string_list (s->chan, NAMES_PROP,
                                       (const gchar * const *) a->pdata);
  return ok;
}

static void
names_rename (WorkspaceStrip *s, gint index, const gchar *name)
{
  gchar **cur = xfconf_channel_get_string_list (s->chan, NAMES_PROP);
  GPtrArray *a = g_ptr_array_new_with_free_func (g_free);
  gint k, len = cur ? (gint) g_strv_length (cur) : 0, total = MAX (len, index + 1);

  for (k = 0; k < total; k++)
    {
      if (k == index)
        g_ptr_array_add (a, g_strdup (name));
      else if (k < len)
        g_ptr_array_add (a, g_strdup (cur[k]));
      else
        {
          WnckWorkspace *ws = wnck_screen_get_workspace (s->screen, k);
          g_ptr_array_add (a, g_strdup (ws ? wnck_workspace_get_name (ws) : ""));
        }
    }
  names_store (s, a);
  g_strfreev (cur);
  g_ptr_array_free (a, TRUE);
}

static void
names_remove (WorkspaceStrip *s, gint index)
{
  gchar **cur;
  GPtrArray *a;
  gint k, len;

  if (s->chan == NULL)
    return;
  cur = xfconf_channel_get_string_list (s->chan, NAMES_PROP);
  len = cur ? (gint) g_strv_length (cur) : 0;
  if (index < len)
    {
      a = g_ptr_array_new_with_free_func (g_free);
      for (k = 0; k < len; k++)
        if (k != index)
          g_ptr_array_add (a, g_strdup (cur[k]));
      names_store (s, a);
      g_ptr_array_free (a, TRUE);
    }
  g_strfreev (cur);
}

/* ---------- rename ---------- */

typedef struct {
  WorkspaceStrip *s;
  gint            index;
  gint            count;
  GtkWidget      *entry;
} RenameCtx;

static void
on_rename_response (GtkDialog *d, gint resp, RenameCtx *r)
{
  const gchar *text = gtk_entry_get_text (GTK_ENTRY (r->entry));

  /* Ignore if the desktop set changed while the dialog was open. */
  if (resp == GTK_RESPONSE_ACCEPT && *text != '\0' &&
      wnck_screen_get_workspace_count (r->s->screen) == r->count)
    names_rename (r->s, r->index, text);
  gtk_widget_destroy (GTK_WIDGET (d));
  g_free (r);
}

static GtkWindow *
strip_parent (WorkspaceStrip *s)
{
  GtkWidget *top = gtk_widget_get_toplevel (s->scroll);
  return GTK_IS_WINDOW (top) ? GTK_WINDOW (top) : NULL;
}

static void
request_rename (WorkspaceStrip *s, gint index)
{
  WnckWorkspace *ws = wnck_screen_get_workspace (s->screen, index);
  RenameCtx *r;
  GtkWidget *d, *box;

  if (s->chan == NULL || ws == NULL)
    return;
  r = g_new0 (RenameCtx, 1);
  r->s = s;
  r->index = index;
  r->count = wnck_screen_get_workspace_count (s->screen);

  d = gtk_dialog_new_with_buttons ("Rename Desktop", strip_parent (s),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        "_Cancel", GTK_RESPONSE_CANCEL, "_Rename", GTK_RESPONSE_ACCEPT, NULL);
  r->entry = gtk_entry_new ();
  gtk_entry_set_text (GTK_ENTRY (r->entry), wnck_workspace_get_name (ws));
  gtk_entry_set_activates_default (GTK_ENTRY (r->entry), TRUE);
  gtk_editable_select_region (GTK_EDITABLE (r->entry), 0, -1);
  box = gtk_dialog_get_content_area (GTK_DIALOG (d));
  gtk_container_set_border_width (GTK_CONTAINER (box), 12);
  gtk_box_pack_start (GTK_BOX (box), r->entry, TRUE, TRUE, 0);
  gtk_dialog_set_default_response (GTK_DIALOG (d), GTK_RESPONSE_ACCEPT);
  g_signal_connect (d, "response", G_CALLBACK (on_rename_response), r);
  gtk_widget_show_all (d);
}

/* ---------- delete ----------
 * XFWM4 only ever removes the LAST desktop when the count is reduced. To
 * delete an arbitrary desktop without losing or scrambling anything, every
 * window is first moved to its final desktop, and only then is the count
 * reduced by one:
 *   windows on a later desktop j  -> j-1
 *   windows on the deleted desktop -> previous desktop (or the new first one)
 * Windows are never closed. Pinned (all-desktops) windows are left alone. */

static void
perform_delete (WorkspaceStrip *s, gint index)
{
  gint n = wnck_screen_get_workspace_count (s->screen);
  gint target = index > 0 ? index - 1 : 0;
  WnckWorkspace *active;
  gint act, act_final;
  GList *l;

  if (n <= 1 || index < 0 || index >= n)
    return;
  wnck_screen_force_update (s->screen);

  for (l = wnck_screen_get_windows (s->screen); l; l = l->next)
    {
      WnckWindow *w = l->data;
      WnckWorkspace *wws = wnck_window_get_workspace (w);
      gint j, dest;

      if (wws == NULL)
        continue;
      j = wnck_workspace_get_number (wws);
      if (j < index)
        continue;
      dest = (j == index) ? target : j - 1;
      if (dest != j)
        wnck_window_move_to_workspace (w, wnck_screen_get_workspace (s->screen, dest));
    }

  active = wnck_screen_get_active_workspace (s->screen);
  act = active ? wnck_workspace_get_number (active) : 0;
  act_final = act > index ? act - 1 : (act == index ? target : act);
  if (act_final != act)
    wnck_workspace_activate (wnck_screen_get_workspace (s->screen, act_final),
                             gtk_get_current_event_time ());

  s->selected = s->selected > index ? s->selected - 1
              : (s->selected == index ? target : s->selected);

  names_remove (s, index);
  s->pending_delete_index = index;
  s->pending_delete_count = n;
  s->deleting = TRUE;
  wnck_screen_change_workspace_count (s->screen, n - 1);
  if (s->deleting)
    s->delete_verify_id = g_timeout_add (500, delete_verify_cb, s);
}

static gboolean
delete_verify_cb (gpointer data)
{
  WorkspaceStrip *s = data;
  s->delete_verify_id = 0;
  if (s->deleting)
    {
      s->deleting = FALSE;
      schedule_rebuild (s);
    }
  return G_SOURCE_REMOVE;
}

static gboolean
delete_animation_done (gpointer data)
{
  WorkspaceStrip *s = data;
  gint index = s->pending_delete_index;
  gint count = s->pending_delete_count;

  s->delete_animation_id = 0;
  if (wnck_screen_get_workspace_count (s->screen) == count)
    perform_delete (s, index);
  return G_SOURCE_REMOVE;
}

static void
animate_delete (WorkspaceStrip *s, gint index)
{
  GList *children, *l;
  Card *target = NULL;

  if (s->delete_animation_id != 0)
    return;

  children = gtk_container_get_children (GTK_CONTAINER (s->box));
  for (l = children; l != NULL; l = l->next)
    {
      Card *c = g_object_get_data (G_OBJECT (l->data), "card");
      if (c != NULL && c->index == index)
        {
          target = c;
          break;
        }
    }
  g_list_free (children);

  if (target == NULL)
    {
      perform_delete (s, index);
      return;
    }

  s->pending_delete_index = index;
  s->pending_delete_count = wnck_screen_get_workspace_count (s->screen);
  animate_card_opacity (target->shell, FALSE);
  gtk_revealer_set_reveal_child (GTK_REVEALER (target->width_revealer), FALSE);
  s->delete_animation_id =
    g_timeout_add (CARD_SLIDE_MS + 30, delete_animation_done, s);
}

typedef struct {
  WorkspaceStrip *s;
  gint            index;
  gint            count;
} DeleteCtx;

static void
on_delete_response (GtkDialog *d, gint resp, DeleteCtx *c)
{
  if (resp == GTK_RESPONSE_ACCEPT &&
      wnck_screen_get_workspace_count (c->s->screen) == c->count)
    animate_delete (c->s, c->index);
  gtk_widget_destroy (GTK_WIDGET (d));
  g_free (c);
}

static void
request_delete (WorkspaceStrip *s, gint index)
{
  WnckWorkspace *ws = wnck_screen_get_workspace (s->screen, index);
  gint n = wnck_screen_get_workspace_count (s->screen), cnt = 0;
  GList *l;
  GtkWidget *d;
  DeleteCtx *c;

  if (ws == NULL || n <= 1)
    return; /* XFWM4 needs at least one desktop */
  if (s->delete_animation_id != 0)
    return;

  wnck_screen_force_update (s->screen);
  for (l = wnck_screen_get_windows (s->screen); l; l = l->next)
    if (wnck_window_get_workspace (l->data) == ws &&
        !wnck_window_is_skip_tasklist (l->data))
      cnt++;

  if (cnt == 0)
    {
      animate_delete (s, index);
      return;
    }

  c = g_new0 (DeleteCtx, 1);
  c->s = s;
  c->index = index;
  c->count = n;
  d = gtk_message_dialog_new (strip_parent (s),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE,
        "Delete \"%s\"?", wnck_workspace_get_name (ws));
  gtk_message_dialog_format_secondary_text (GTK_MESSAGE_DIALOG (d),
        "%d open window%s will be moved to the %s desktop. "
        "No windows will be closed.",
        cnt, cnt == 1 ? "" : "s", index > 0 ? "previous" : "next");
  gtk_dialog_add_button (GTK_DIALOG (d), "_Cancel", GTK_RESPONSE_CANCEL);
  gtk_dialog_add_button (GTK_DIALOG (d), "_Delete Desktop", GTK_RESPONSE_ACCEPT);
  gtk_dialog_set_default_response (GTK_DIALOG (d), GTK_RESPONSE_CANCEL);
  g_signal_connect (d, "response", G_CALLBACK (on_delete_response), c);
  gtk_widget_show_all (d);
}

/* ---------- card hover / keyboard ---------- */

static void
on_close_clicked (GtkButton *b, Card *c)
{
  (void) b;
  request_delete (c->strip, c->index);
}

static gboolean
on_card_enter (GtkWidget *w, GdkEventCrossing *ev, Card *c)
{
  (void) w; (void) ev;
  gtk_style_context_add_class (gtk_widget_get_style_context (c->surface),
                               "hovered");
  if (c->close_btn != NULL &&
      wnck_screen_get_workspace_count (c->strip->screen) > 1)
    gtk_widget_show (c->close_btn);
  return FALSE;
}

static gboolean
on_card_leave (GtkWidget *w, GdkEventCrossing *ev, Card *c)
{
  (void) w;
  if (ev->detail != GDK_NOTIFY_INFERIOR && c->close_btn != NULL)
    gtk_widget_hide (c->close_btn);
  if (ev->detail != GDK_NOTIFY_INFERIOR)
    gtk_style_context_remove_class (gtk_widget_get_style_context (c->surface),
                                    "hovered");
  return FALSE;
}

/* ---------- context menu ---------- */

typedef struct {
  WorkspaceStrip *s;
  gint            index;
} MenuCtx;

static void
menu_switch (GtkMenuItem *item, MenuCtx *m)
{
  WnckWorkspace *ws = wnck_screen_get_workspace (m->s->screen, m->index);
  (void) item;
  if (ws == NULL)
    return;
  select_index (m->s, m->index);
  /* Activation runs in overview finish_hide after the close animation. */
  if (m->s->act_cb)
    m->s->act_cb (m->s->data);
}

static void
menu_rename (GtkMenuItem *item, MenuCtx *m)
{
  (void) item;
  request_rename (m->s, m->index);
}

static void
menu_delete (GtkMenuItem *item, MenuCtx *m)
{
  (void) item;
  request_delete (m->s, m->index);
}

static void
card_menu_popup (Card *c, const GdkEvent *ev, GtkWidget *anchor)
{
  WorkspaceStrip *s = c->strip;
  GtkWidget *menu, *item;
  MenuCtx *m;

  if (c->index < 0)
    return; /* the New Workspace tile has no menu */
  menu = gtk_menu_new ();
  m = g_new0 (MenuCtx, 1);
  m->s = s;
  m->index = c->index;
  g_object_set_data_full (G_OBJECT (menu), "ctx", m, g_free);

  item = gtk_menu_item_new_with_mnemonic ("_Switch to this desktop");
  g_signal_connect (item, "activate", G_CALLBACK (menu_switch), m);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);

  item = gtk_menu_item_new_with_mnemonic ("_Rename\342\200\246");
  gtk_widget_set_sensitive (item, s->chan != NULL);   /* needs xfconf */
  g_signal_connect (item, "activate", G_CALLBACK (menu_rename), m);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);

  item = gtk_menu_item_new_with_mnemonic ("_Delete desktop");
  gtk_widget_set_sensitive (item, wnck_screen_get_workspace_count (s->screen) > 1);
  g_signal_connect (item, "activate", G_CALLBACK (menu_delete), m);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);

  utils_menu_popup (menu, ev, anchor);
}

static gboolean
on_card_key (GtkWidget *w, GdkEventKey *ev, Card *c)
{
  if (ev->keyval == GDK_KEY_Return || ev->keyval == GDK_KEY_KP_Enter ||
      ev->keyval == GDK_KEY_space)
    {
      /* Enter: close overview; desktop activates after the close animation. */
      WnckWorkspace *ws = wnck_screen_get_workspace (c->strip->screen, c->index);
      if (ws != NULL)
        {
          select_index (c->strip, c->index);
          if (c->strip->act_cb)
            c->strip->act_cb (c->strip->data);
        }
      return TRUE;
    }
  if (ev->keyval == GDK_KEY_F2)
    {
      request_rename (c->strip, c->index);
      return TRUE;
    }
  if (ev->keyval == GDK_KEY_Delete || ev->keyval == GDK_KEY_KP_Delete)
    {
      request_delete (c->strip, c->index);
      return TRUE;
    }
  if (ev->keyval == GDK_KEY_Menu ||
      (ev->keyval == GDK_KEY_F10 && (ev->state & GDK_SHIFT_MASK)))
    {
      card_menu_popup (c, NULL, w);
      return TRUE;
    }
  return FALSE;
}

/* ---------- building ---------- */

/* ---------- drag and drop: move a real window to this desktop ---------- */

typedef struct {
  gulong xid;
  gint   index;
} MoveCheck;

/* wnck_window_move_to_workspace() is a request to the window manager; check
 * shortly afterwards that it was honoured instead of assuming it. */
static gboolean
verify_move (gpointer data)
{
  MoveCheck *m = data;
  WnckScreen *screen = wnck_handle_get_default_screen (utils_wnck_handle ());
  WnckWindow *w = wnck_handle_get_window (utils_wnck_handle (), m->xid);
  WnckWorkspace *ws = screen ? wnck_screen_get_workspace (screen, m->index) : NULL;

  if (w != NULL && ws != NULL && !wnck_window_is_on_workspace (w, ws))
    g_warning ("workspace-overview: moving window 0x%lx to desktop %d failed",
               m->xid, m->index + 1);
  g_free (m);
  return G_SOURCE_REMOVE;
}

static gboolean
card_drag_accept (gulong xid, gpointer data)
{
  Card *c = data;
  WnckWindow *w = wnck_handle_get_window (utils_wnck_handle (), xid);          /* NULL if it vanished */
  if (c->index < 0)
    return w != NULL && c->strip->pending_window_xid == 0;
  WnckWorkspace *ws = wnck_screen_get_workspace (c->strip->screen, c->index);

  /* Pinned (all-desktop) windows count as already being here: left alone. */
  return w != NULL && ws != NULL && !wnck_window_is_on_workspace (w, ws);
}

static gboolean
card_drag_drop (gulong xid, gpointer data)
{
  Card *c = data;
  WnckWindow *w = wnck_handle_get_window (utils_wnck_handle (), xid);
  WnckWorkspace *ws;
  MoveCheck *m;

  if (w == NULL)
    return FALSE;
  if (c->index < 0)
    {
      if (c->strip->pending_window_xid != 0)
        return FALSE;
      c->strip->pending_window_xid = xid;
      create_workspace (c->strip);
      return TRUE;
    }
  ws = wnck_screen_get_workspace (c->strip->screen, c->index);
  if (ws == NULL)
    return FALSE;
  /* Keeps minimized/maximized state: only _NET_WM_DESKTOP changes. */
  wnck_window_move_to_workspace (w, ws);
  m = g_new0 (MoveCheck, 1);
  m->xid = xid;
  m->index = c->index;
  g_timeout_add (500, verify_move, m);
  return TRUE;
}

static GtkWidget *
make_card (WorkspaceStrip *s, gint index, const gchar *name)
{
  GtkWidget *shell = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  GtkWidget *eb = gtk_event_box_new ();
  GtkWidget *vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  GtkWidget *content = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  GtkWidget *revealer = gtk_revealer_new ();
  GtkWidget *width_revealer = gtk_revealer_new ();
  GtkWidget *overlay = gtk_overlay_new ();
  GtkWidget *preview = gtk_drawing_area_new ();
  GtkWidget *row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  Card *c = g_new0 (Card, 1);
  AtkObject *acc;
  gboolean animate_in = s->select_new &&
    index == wnck_screen_get_workspace_count (s->screen) - 1;

  c->strip = s;
  c->index = index;
  c->shell = shell;
  c->surface = eb;
  c->revealer = revealer;
  c->width_revealer = width_revealer;
  if (animate_in)
    gtk_widget_set_opacity (shell, 0.0);
  g_object_set_data_full (G_OBJECT (shell), "card", c, card_free);

  gtk_revealer_set_transition_type (
    GTK_REVEALER (revealer),
    animate_in ? GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN
               : GTK_REVEALER_TRANSITION_TYPE_SLIDE_UP);
  gtk_revealer_set_transition_duration (GTK_REVEALER (revealer), CARD_SLIDE_MS);
  gtk_revealer_set_reveal_child (GTK_REVEALER (revealer), !animate_in);
  gtk_revealer_set_transition_type (GTK_REVEALER (width_revealer),
                                    GTK_REVEALER_TRANSITION_TYPE_SLIDE_LEFT);
  gtk_revealer_set_transition_duration (GTK_REVEALER (width_revealer),
                                        CARD_SLIDE_MS);
  gtk_revealer_set_reveal_child (GTK_REVEALER (width_revealer), !animate_in);

  gtk_style_context_add_class (gtk_widget_get_style_context (eb), "ws-card");
  if (index < 0)
    gtk_style_context_add_class (gtk_widget_get_style_context (eb),
                                 "new-workspace");
  gtk_widget_set_can_focus (eb, TRUE);
  gtk_widget_add_events (eb, GDK_BUTTON_PRESS_MASK | GDK_ENTER_NOTIFY_MASK |
                             GDK_LEAVE_NOTIFY_MASK);

  gtk_widget_set_size_request (preview, s->card_w, s->card_w * 9 / 16);
  g_signal_connect (preview, "draw", G_CALLBACK (on_preview_draw), c);
  gtk_container_add (GTK_CONTAINER (overlay), preview);

  gtk_style_context_add_class (gtk_widget_get_style_context (row), "ws-name-row");

  c->name = gtk_label_new (name);
  gtk_style_context_add_class (gtk_widget_get_style_context (c->name), "ws-name");
  gtk_label_set_ellipsize (GTK_LABEL (c->name), PANGO_ELLIPSIZE_END);
  gtk_label_set_max_width_chars (GTK_LABEL (c->name), 18);
  gtk_box_pack_start (GTK_BOX (row), c->name, FALSE, FALSE, 0);

  if (index >= 0)
    {
      gchar *label;

      /* Hover close button (shown only while the pointer is over the card). */
      c->close_btn = gtk_button_new_with_label ("\342\234\225"); /* "✕" */
      gtk_style_context_add_class (gtk_widget_get_style_context (c->close_btn),
                                   "ws-close");
      gtk_button_set_relief (GTK_BUTTON (c->close_btn), GTK_RELIEF_NONE);
      gtk_widget_set_halign (c->close_btn, GTK_ALIGN_END);
      gtk_widget_set_valign (c->close_btn, GTK_ALIGN_START);
      gtk_widget_set_margin_top (c->close_btn, 6);
      gtk_widget_set_margin_end (c->close_btn, 6);
      gtk_widget_set_no_show_all (c->close_btn, TRUE);
      label = g_strdup_printf ("Delete %s", name);
      atk_object_set_name (gtk_widget_get_accessible (c->close_btn), label);
      gtk_widget_set_tooltip_text (c->close_btn, label);
      g_free (label);
      g_signal_connect (c->close_btn, "clicked", G_CALLBACK (on_close_clicked), c);
      gtk_overlay_add_overlay (GTK_OVERLAY (overlay), c->close_btn);

      g_signal_connect (eb, "enter-notify-event", G_CALLBACK (on_card_enter), c);
      g_signal_connect (eb, "leave-notify-event", G_CALLBACK (on_card_leave), c);
      g_signal_connect (eb, "key-press-event", G_CALLBACK (on_card_key), c);
      drag_drop_dest_attach (eb, card_drag_accept, card_drag_drop, c);
    }
  else
    {
      drag_drop_dest_attach (eb, card_drag_accept, card_drag_drop, c);
      g_signal_connect (eb, "key-press-event", G_CALLBACK (on_tile_key), c);
      g_signal_connect (eb, "enter-notify-event", G_CALLBACK (on_card_enter), c);
      g_signal_connect (eb, "leave-notify-event", G_CALLBACK (on_card_leave), c);
    }
  gtk_widget_set_halign (row, GTK_ALIGN_CENTER);

  gtk_box_pack_start (GTK_BOX (vbox), overlay, FALSE, FALSE, 0);
  gtk_container_add (GTK_CONTAINER (eb), vbox);
  gtk_box_pack_start (GTK_BOX (content), eb, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (content), row, FALSE, FALSE, 0);
  gtk_container_add (GTK_CONTAINER (revealer), content);
  gtk_container_add (GTK_CONTAINER (width_revealer), revealer);
  gtk_box_pack_start (GTK_BOX (shell), width_revealer, FALSE, FALSE, 0);

  acc = gtk_widget_get_accessible (eb);
  atk_object_set_name (acc, name);

  g_signal_connect (eb, "button-press-event",
                    G_CALLBACK (index < 0 ? on_tile_press : on_card_press), c);
  return shell;
}

static void
finish_workspace_delete (WorkspaceStrip *s)
{
  gint i, n = wnck_screen_get_workspace_count (s->screen);
  GList *children = gtk_container_get_children (GTK_CONTAINER (s->box)), *l;

  for (l = children; l != NULL; l = l->next)
    {
      GtkWidget *card_widget = GTK_WIDGET (l->data);
      Card *c = g_object_get_data (G_OBJECT (card_widget), "card");
      WnckWorkspace *ws;

      if (c == NULL || c->index < 0)
        continue;
      if (c->index == s->pending_delete_index)
        {
          gtk_widget_destroy (card_widget);
          continue;
        }
      if (c->index > s->pending_delete_index)
        c->index--;

      ws = wnck_screen_get_workspace (s->screen, c->index);
      if (ws == NULL)
        continue;
      for (i = 0; i < n; i++)
        {
          WnckWorkspace *old_ws = wnck_screen_get_workspace (s->screen, i);
          if (old_ws != NULL)
            g_signal_handlers_disconnect_by_data (old_ws, card_widget);
        }
      g_signal_connect_object (ws, "name-changed",
                               G_CALLBACK (on_name_changed), card_widget, 0);
      on_name_changed (ws, card_widget);
    }
  g_list_free (children);

  s->deleting = FALSE;
  if (s->delete_verify_id != 0)
    {
      g_source_remove (s->delete_verify_id);
      s->delete_verify_id = 0;
    }
  s->selected = CLAMP (s->selected, 0, MAX (n - 1, 0));
  gtk_widget_queue_resize (s->box);
  select_index (s, s->selected);
  workspace_strip_focus_selected (s);
}

static void
append_created_workspace (WorkspaceStrip *s)
{
  gint n = wnck_screen_get_workspace_count (s->screen);
  WnckWorkspace *ws = n > 0 ? wnck_screen_get_workspace (s->screen, n - 1) : NULL;
  GtkWidget *card;
  Card *c;

  if (ws == NULL)
    {
      s->select_new = FALSE;
      rebuild (s);
      return;
    }

  card = make_card (s, n - 1, wnck_workspace_get_name (ws));
  c = g_object_get_data (G_OBJECT (card), "card");
  g_signal_connect_object (ws, "name-changed",
                           G_CALLBACK (on_name_changed), card, 0);
  gtk_box_pack_start (GTK_BOX (s->box), card, FALSE, FALSE, 0);
  gtk_box_reorder_child (GTK_BOX (s->box), card, n - 1);
  gtk_widget_show_all (card);
  gtk_revealer_set_reveal_child (GTK_REVEALER (c->revealer), TRUE);
  gtk_revealer_set_reveal_child (GTK_REVEALER (c->width_revealer), TRUE);
  animate_card_opacity (card, TRUE);
  if (s->pending_window_xid != 0)
    {
      gulong xid = s->pending_window_xid;
      WnckWindow *window = wnck_handle_get_window (utils_wnck_handle (), xid);

      s->pending_window_xid = 0;
      if (window != NULL)
        {
          MoveCheck *m;
          wnck_window_move_to_workspace (window, ws);
          m = g_new0 (MoveCheck, 1);
          m->xid = xid;
          m->index = n - 1;
          g_timeout_add (500, verify_move, m);
        }
    }
  s->select_new = FALSE;
  select_index (s, n - 1);
  workspace_strip_focus_selected (s);
}

static void
rebuild (WorkspaceStrip *s)
{
  gint i, n = wnck_screen_get_workspace_count (s->screen);
  GtkWidget *new_card = NULL;
  GList *children = gtk_container_get_children (GTK_CONTAINER (s->box)), *l;

  for (l = children; l; l = l->next)
    gtk_widget_destroy (GTK_WIDGET (l->data));
  g_list_free (children);

  for (i = 0; i < n; i++)
    {
      WnckWorkspace *ws = wnck_screen_get_workspace (s->screen, i);
      GtkWidget *card = make_card (s, i, wnck_workspace_get_name (ws));
      if (s->select_new && i == n - 1)
        new_card = card;
      /* handler is dropped automatically when the card widget dies */
      g_signal_connect_object (ws, "name-changed",
                               G_CALLBACK (on_name_changed), card, 0);
      gtk_box_pack_start (GTK_BOX (s->box), card, FALSE, FALSE, 0);
    }
  gtk_box_pack_start (GTK_BOX (s->box),
                      make_card (s, -1, "New Workspace"), FALSE, FALSE, 0);
  gtk_widget_show_all (s->box);
  if (new_card != NULL)
    {
      Card *c = g_object_get_data (G_OBJECT (new_card), "card");
      gtk_revealer_set_reveal_child (GTK_REVEALER (c->revealer), TRUE);
      gtk_revealer_set_reveal_child (GTK_REVEALER (c->width_revealer), TRUE);
      animate_card_opacity (new_card, TRUE);
    }

  if (s->select_new)
    {
      s->selected = n - 1;
      s->select_new = FALSE;
    }
  s->built = TRUE;
  s->built_count = n;
  s->selected = CLAMP (s->selected, 0, MAX (n - 1, 0));
  select_index (s, s->selected);

  /* Keep the focused/selected card in view when many workspaces exist. */
  gtk_container_set_focus_hadjustment (GTK_CONTAINER (s->box),
      gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (s->scroll)));
}

static gboolean
rebuild_idle (gpointer data)
{
  WorkspaceStrip *s = data;
  s->idle_id = 0;
  /* Don't destroy drop targets in the middle of a drag. */
  if (drag_drop_is_active ())
    {
      s->idle_id = g_timeout_add (200, rebuild_idle, s);
      return G_SOURCE_REMOVE;
    }
  if (s->select_new)
    append_created_workspace (s);
  else
    rebuild (s);
  return G_SOURCE_REMOVE;
}

static void
schedule_rebuild (WorkspaceStrip *s)
{
  if (s->idle_id == 0)
    s->idle_id = g_idle_add (rebuild_idle, s);
}

/* ---------- libwnck signals ---------- */

static void
on_ws_changed (WnckScreen *screen, WnckWorkspace *ws, WorkspaceStrip *s)
{
  (void) screen; (void) ws;
  if (s->deleting)
    {
      wnck_screen_force_update (s->screen);
      if (wnck_screen_get_workspace_count (s->screen) ==
          s->pending_delete_count - 1)
        finish_workspace_delete (s);
      return;
    }
  schedule_rebuild (s);
}

static void
on_active_changed (WnckScreen *screen, WnckWorkspace *prev, WorkspaceStrip *s)
{
  (void) screen; (void) prev;
  update_styles (s);
}

/* ---------- public API ---------- */

WorkspaceStrip *
workspace_strip_new (WorkspaceSelectedFunc sel_cb,
                     WorkspaceActivatedFunc act_cb, gpointer data)
{
  WorkspaceStrip *s = g_new0 (WorkspaceStrip, 1);

  s->screen = wnck_handle_get_default_screen (utils_wnck_handle ());
  if (s->screen == NULL)
    {
      g_free (s);
      return NULL;
    }
  wnck_screen_force_update (s->screen);
  s->sel_cb = sel_cb;
  s->act_cb = act_cb;
  s->data = data;
  s->card_w = 200;
  s->wp_cache = g_hash_table_new_full (g_str_hash, g_str_equal, g_free,
                                       (GDestroyNotify) cairo_surface_destroy);

  {
    GError *err = NULL;
    if (xfconf_init (&err))
      {
        s->xfconf_up = TRUE;
        s->chan = xfconf_channel_get ("xfwm4");
        s->desktop_chan = xfconf_channel_get ("xfce4-desktop");
        g_signal_connect (s->desktop_chan, "property-changed",
                          G_CALLBACK (on_backdrop_changed), s);
      }
    else
      {
        g_message ("workspace-overview: xfconf unavailable, renaming disabled: %s",
                   err->message);
        g_clear_error (&err);
      }
  }

  s->scroll = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (s->scroll),
                                  GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
  gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (s->scroll),
                                       GTK_SHADOW_NONE);
  s->box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, CARD_SPACING);
  gtk_widget_set_halign (s->box, GTK_ALIGN_CENTER);
  gtk_container_set_border_width (GTK_CONTAINER (s->box), 12);
  gtk_container_add (GTK_CONTAINER (s->scroll), s->box);

  g_signal_connect (s->screen, "workspace-created", G_CALLBACK (on_ws_changed), s);
  g_signal_connect (s->screen, "workspace-destroyed", G_CALLBACK (on_ws_changed), s);
  g_signal_connect (s->screen, "active-workspace-changed",
                    G_CALLBACK (on_active_changed), s);
  return s;
}

GtkWidget *
workspace_strip_widget (WorkspaceStrip *s)
{
  return s->scroll;
}

void
workspace_strip_reset (WorkspaceStrip *s, gint card_width)
{
  WnckWorkspace *active;
  gboolean reuse;

  reuse = s->built && s->card_w == card_width && !s->deleting &&
          s->idle_id == 0 && s->delete_animation_id == 0 &&
          s->built_count == wnck_screen_get_workspace_count (s->screen);

  s->card_w = card_width;
  wnck_screen_force_update (s->screen);
  active = wnck_screen_get_active_workspace (s->screen);
  s->selected = active ? wnck_workspace_get_number (active) : 0;

  if (reuse)
    {
      /* Same desktops, same size: keep the existing cards instead of
       * destroying and rebuilding every widget on each open. Cards are told
       * about desktop create/destroy/rename by libwnck, even while hidden.
       * Leave-notify never arrives while the overlay is hidden, so clear
       * leftover hover state. */
      GList *children = gtk_container_get_children (GTK_CONTAINER (s->box)), *l;

      for (l = children; l != NULL; l = l->next)
        {
          Card *c = g_object_get_data (G_OBJECT (l->data), "card");
          if (c == NULL)
            continue;
          gtk_style_context_remove_class (gtk_widget_get_style_context (c->surface),
                                          "hovered");
          if (c->close_btn != NULL)
            gtk_widget_hide (c->close_btn);
        }
      g_list_free (children);
      select_index (s, s->selected);   /* styles, redraw, notify selection */
    }
  else
    rebuild (s);
  workspace_strip_focus_selected (s);   /* arrow keys work immediately */
}

void
workspace_strip_set_monitor (WorkspaceStrip *s, gint monitor)
{
  if (s == NULL)
    return;
  monitor = MAX (monitor, 0);
  if (monitor != s->monitor)
    {
      s->monitor = monitor;
      invalidate_card_wallpapers (s);
    }
}

void
workspace_strip_activate_selected (WorkspaceStrip *s)
{
  WnckWorkspace *ws;

  if (s == NULL)
    return;
  ws = wnck_screen_get_workspace (s->screen, s->selected);
  if (ws != NULL)
    wnck_workspace_activate (ws, gtk_get_current_event_time ());
}

void
workspace_strip_set_preview_func (WorkspaceStrip *s, WorkspacePreviewFunc fn,
                                  gpointer data)
{
  s->preview_fn = fn;
  s->preview_data = data;
}

static void
queue_card_redraw (GtkWidget *child, gpointer unused)
{
  Card *c = g_object_get_data (G_OBJECT (child), "card");
  (void) unused;
  if (c != NULL)
    gtk_widget_queue_draw (c->surface);
}

void
workspace_strip_queue_redraw (WorkspaceStrip *s)
{
  if (s != NULL)
    gtk_container_foreach (GTK_CONTAINER (s->box), queue_card_redraw, NULL);
}

static GtkWidget *
focus_widget (WorkspaceStrip *s)
{
  GtkWidget *top = gtk_widget_get_toplevel (s->scroll);
  return GTK_IS_WINDOW (top) ? gtk_window_get_focus (GTK_WINDOW (top)) : NULL;
}

gboolean
workspace_strip_has_focus (WorkspaceStrip *s)
{
  GtkWidget *f = focus_widget (s);
  return f != NULL && gtk_widget_is_ancestor (f, s->scroll);
}

void
workspace_strip_focus_selected (WorkspaceStrip *s)
{
  GList *children = gtk_container_get_children (GTK_CONTAINER (s->box)), *l;

  for (l = children; l; l = l->next)
    {
      Card *c = g_object_get_data (G_OBJECT (l->data), "card");
      if (c != NULL && c->index == s->selected)
        {
          gtk_widget_grab_focus (c->surface);
          break;
        }
    }
  g_list_free (children);
}

gboolean
workspace_strip_navigate (WorkspaceStrip *s, GtkDirectionType dir)
{
  GList *children, *l;
  GtkWidget *focus = focus_widget (s);
  gint i, n, cur = -1, sel = 0, next;
  Card *target;

  if (dir != GTK_DIR_LEFT && dir != GTK_DIR_RIGHT)
    return FALSE;
  children = gtk_container_get_children (GTK_CONTAINER (s->box));
  n = g_list_length (children);
  for (l = children, i = 0; l; l = l->next, i++)
    {
      Card *c = g_object_get_data (G_OBJECT (l->data), "card");
      if (c == NULL)
        continue;
      if (c->surface == focus)
        cur = i;
      if (c->index == s->selected)
        sel = i;
    }
  if (cur < 0)
    cur = sel;
  next = CLAMP (cur + (dir == GTK_DIR_LEFT ? -1 : 1), 0, MAX (n - 1, 0));
  target = n > 0 ? g_object_get_data (G_OBJECT (g_list_nth_data (children, next)), "card") : NULL;
  g_list_free (children);
  if (target == NULL)
    return TRUE;
  gtk_widget_grab_focus (target->surface);
  if (target->index >= 0)
    select_index (s, target->index);      /* preview follows the focus */
  return TRUE;
}

void
workspace_strip_free (WorkspaceStrip *s)
{
  if (s == NULL)
    return;
  if (s->idle_id)
    g_source_remove (s->idle_id);
  if (s->delete_animation_id)
    g_source_remove (s->delete_animation_id);
  if (s->delete_verify_id)
    g_source_remove (s->delete_verify_id);
  g_signal_handlers_disconnect_by_data (s->screen, s);
  if (s->desktop_chan != NULL)
    g_signal_handlers_disconnect_by_data (s->desktop_chan, s);
  if (s->xfconf_up)
    xfconf_shutdown ();
  if (s->wp_cache != NULL)
    g_hash_table_destroy (s->wp_cache);
  g_free (s);
}
