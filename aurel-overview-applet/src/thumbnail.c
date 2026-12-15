/* Window previews via XComposite + XDamage.
 *
 *  - XDamage (ReportNonEmpty) tells us that a window changed. The damage
 *    region is only cleared when we actually capture, so a busy window
 *    (video, terminal output) produces at most one event per capture.
 *  - XCompositeNameWindowPixmap gives the window's off-screen contents.
 *  - The pixmap is scaled down on the X server (XRender, repeated 2x
 *    halving + a final fit), so only a thumbnail-sized image is ever
 *    transferred to the client.
 *  - Captures run from a throttled timeout, a few per tick, never all at once.
 *  - If the XFWM4 compositor is off, windows are redirected by us
 *    (CompositeRedirectAutomatic) so they can still be captured.
 *  - Windows that are not viewable (minimized, on another desktop) cannot be
 *    captured; their last thumbnail is kept. */

#include "thumbnail.h"

#include <gdk/gdk.h>
#include <gdk/gdkx.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/Xdamage.h>
#include <cairo-xlib.h>

#define TICK_VISIBLE_MS     50
#define TICK_HIDDEN_MS      2000
#define INTERVAL_VISIBLE_US (500 * 1000)
#define INTERVAL_HIDDEN_US  (10 * 1000 * 1000)
#define BUDGET_VISIBLE      3
#define BUDGET_HIDDEN       1

typedef struct {
  ThumbCache      *c;
  gulong           xid;
  Damage           damage;
  gboolean         dirty;
  gboolean         we_redirected;
  gint64           last_capture;
  cairo_surface_t *thumb;
} Entry;

struct _ThumbCache {
  GdkDisplay      *gdisp;
  Display         *dpy;
  gint             damage_event_base;
  Atom             cm_atom;
  gboolean         visible;
  gint             w, h;
  GHashTable      *entries;
  guint            timer;
  ThumbUpdatedFunc cb;
  gpointer         data;
};

static gboolean tick (gpointer data);

static void
arm (ThumbCache *c)
{
  if (c->timer == 0)
    c->timer = g_timeout_add (c->visible ? TICK_VISIBLE_MS : TICK_HIDDEN_MS, tick, c);
}

static void
entry_free (gpointer p)
{
  Entry *e = p;
  ThumbCache *c = e->c;

  gdk_x11_display_error_trap_push (c->gdisp);
  if (e->damage != None)
    XDamageDestroy (c->dpy, e->damage);
  if (e->we_redirected)
    XCompositeUnredirectWindow (c->dpy, e->xid, CompositeRedirectAutomatic);
  gdk_x11_display_error_trap_pop_ignored (c->gdisp);

  if (e->thumb != NULL)
    cairo_surface_destroy (e->thumb);
  g_free (e);
}

/* ---------- scaling (server side as far as possible) ---------- */

static cairo_surface_t *
scale_down (cairo_surface_t *src, gint sw, gint sh, gint box_w, gint box_h)
{
  double s = MIN (1.0, MIN ((double) box_w / sw, (double) box_h / sh));
  gint ow = MAX (1, (gint) (sw * s + 0.5));
  gint oh = MAX (1, (gint) (sh * s + 0.5));
  cairo_content_t content = cairo_surface_get_content (src);
  cairo_surface_t *cur = cairo_surface_reference (src), *img;
  gint cw = sw, ch = sh;
  cairo_t *cr;

  /* Halve on the server while the source is still more than 2x too big:
   * a bilinear 2:1 step is an exact 2x2 average, which keeps text readable. */
  while (cw / 2 >= ow && ch / 2 >= oh)
    {
      gint nw = cw / 2, nh = ch / 2;
      cairo_surface_t *next = cairo_surface_create_similar (cur, content, nw, nh);

      cr = cairo_create (next);
      cairo_set_operator (cr, CAIRO_OPERATOR_SOURCE);
      cairo_scale (cr, (double) nw / cw, (double) nh / ch);
      cairo_set_source_surface (cr, cur, 0, 0);
      cairo_pattern_set_filter (cairo_get_source (cr), CAIRO_FILTER_BILINEAR);
      cairo_pattern_set_extend (cairo_get_source (cr), CAIRO_EXTEND_PAD);
      cairo_paint (cr);
      cairo_destroy (cr);

      cairo_surface_destroy (cur);
      cur = next;
      cw = nw;
      ch = nh;
      if (cairo_surface_status (cur) != CAIRO_STATUS_SUCCESS)
        break;
    }

  img = cairo_image_surface_create (content == CAIRO_CONTENT_COLOR
                                    ? CAIRO_FORMAT_RGB24 : CAIRO_FORMAT_ARGB32,
                                    ow, oh);
  cr = cairo_create (img);
  cairo_set_operator (cr, CAIRO_OPERATOR_SOURCE);
  cairo_scale (cr, (double) ow / cw, (double) oh / ch);
  cairo_set_source_surface (cr, cur, 0, 0);
  cairo_pattern_set_filter (cairo_get_source (cr), CAIRO_FILTER_GOOD);
  cairo_pattern_set_extend (cairo_get_source (cr), CAIRO_EXTEND_PAD);
  cairo_paint (cr);
  cairo_destroy (cr);
  cairo_surface_destroy (cur);
  return img;
}

/* ---------- capture ---------- */

static gboolean
compositor_active (ThumbCache *c)
{
  return XGetSelectionOwner (c->dpy, c->cm_atom) != None;
}

static void
capture (ThumbCache *c, Entry *e)
{
  XWindowAttributes wa;
  Pixmap pm;
  cairo_surface_t *src, *result;
  gint err;

  e->dirty = FALSE;
  gdk_x11_display_error_trap_push (c->gdisp);
  /* Re-arm damage reporting: the next change produces a new event. */
  XDamageSubtract (c->dpy, e->damage, None, None);

  if (!XGetWindowAttributes (c->dpy, e->xid, &wa) || wa.map_state != IsViewable ||
      wa.class == InputOnly || wa.width < 2 || wa.height < 2)
    {
      /* Minimized, on another desktop or gone: keep the last thumbnail. */
      gdk_x11_display_error_trap_pop_ignored (c->gdisp);
      return;
    }

  if (!e->we_redirected && !compositor_active (c))
    {
      XCompositeRedirectWindow (c->dpy, e->xid, CompositeRedirectAutomatic);
      e->we_redirected = TRUE;
    }

  pm = XCompositeNameWindowPixmap (c->dpy, e->xid);
  src = cairo_xlib_surface_create (c->dpy, pm, wa.visual, wa.width, wa.height);
  result = scale_down (src, wa.width, wa.height, c->w, c->h);
  cairo_surface_destroy (src);
  XFreePixmap (c->dpy, pm);
  err = gdk_x11_display_error_trap_pop (c->gdisp);

  if (err != 0 || cairo_surface_status (result) != CAIRO_STATUS_SUCCESS)
    {
      cairo_surface_destroy (result);
      /* The window may not have been redirected by anyone: do it ourselves
       * once and try again on the next tick. */
      if (!e->we_redirected)
        {
          gdk_x11_display_error_trap_push (c->gdisp);
          XCompositeRedirectWindow (c->dpy, e->xid, CompositeRedirectAutomatic);
          gdk_x11_display_error_trap_pop_ignored (c->gdisp);
          e->we_redirected = TRUE;
          e->dirty = TRUE;
        }
      return;
    }

  if (e->thumb != NULL)
    cairo_surface_destroy (e->thumb);
  e->thumb = result;
  if (c->cb != NULL)
    c->cb (e->xid, c->data);
}

static gboolean
tick (gpointer data)
{
  ThumbCache *c = data;
  gint64 now = g_get_monotonic_time ();
  gint64 interval = c->visible ? INTERVAL_VISIBLE_US : INTERVAL_HIDDEN_US;
  gint budget = c->visible ? BUDGET_VISIBLE : BUDGET_HIDDEN;
  gboolean pending = FALSE;
  GHashTableIter it;
  gpointer v;

  g_hash_table_iter_init (&it, c->entries);
  while (g_hash_table_iter_next (&it, NULL, &v))
    {
      Entry *e = v;
      if (!e->dirty)
        continue;
      if (budget > 0 && now - e->last_capture >= interval)
        {
          budget--;
          e->last_capture = now;
          capture (c, e);
          if (e->dirty)
            pending = TRUE;
        }
      else
        pending = TRUE;
    }

  if (!pending)
    c->timer = 0;
  return pending ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

/* ---------- XDamage events ---------- */

static GdkFilterReturn
damage_filter (GdkXEvent *xev, GdkEvent *ev, gpointer data)
{
  ThumbCache *c = data;
  XEvent *x = xev;
  (void) ev;

  if (x->type == c->damage_event_base + XDamageNotify)
    {
      XDamageNotifyEvent *d = (XDamageNotifyEvent *) x;
      Entry *e = g_hash_table_lookup (c->entries, GSIZE_TO_POINTER (d->drawable));
      if (e != NULL)
        {
          e->dirty = TRUE;
          arm (c);
        }
    }
  return GDK_FILTER_CONTINUE;
}

/* ---------- public API ---------- */

ThumbCache *
thumb_cache_new (ThumbUpdatedFunc cb, gpointer data)
{
  GdkDisplay *gd = gdk_display_get_default ();
  ThumbCache *c;
  Display *dpy;
  gint ev, err, maj = 0, min = 0, dmaj = 0, dmin = 0;
  gchar *name;

  if (gd == NULL || !GDK_IS_X11_DISPLAY (gd))
    {
      g_message ("workspace-overview: not an X11 display, previews disabled");
      return NULL;
    }
  dpy = GDK_DISPLAY_XDISPLAY (gd);
  if (!XCompositeQueryExtension (dpy, &ev, &err) ||
      !XCompositeQueryVersion (dpy, &maj, &min) || (maj == 0 && min < 2))
    {
      g_message ("workspace-overview: XComposite >= 0.2 missing, using icon previews");
      return NULL;
    }
  if (!XDamageQueryExtension (dpy, &ev, &err) ||
      !XDamageQueryVersion (dpy, &dmaj, &dmin))
    {
      g_message ("workspace-overview: XDamage missing, using icon previews");
      return NULL;
    }

  c = g_new0 (ThumbCache, 1);
  c->gdisp = gd;
  c->dpy = dpy;
  c->damage_event_base = ev;
  c->w = 260;
  c->h = 146;
  c->cb = cb;
  c->data = data;
  name = g_strdup_printf ("_NET_WM_CM_S%d", DefaultScreen (dpy));
  c->cm_atom = XInternAtom (dpy, name, False);
  g_free (name);
  c->entries = g_hash_table_new_full (g_direct_hash, g_direct_equal, NULL, entry_free);
  gdk_window_add_filter (NULL, damage_filter, c);
  return c;
}

void
thumb_cache_free (ThumbCache *c)
{
  if (c == NULL)
    return;
  gdk_window_remove_filter (NULL, damage_filter, c);
  if (c->timer)
    g_source_remove (c->timer);
  g_hash_table_destroy (c->entries);
  g_free (c);
}

void
thumb_cache_set_target (ThumbCache *c, gint w, gint h)
{
  c->w = MAX (w, 16);
  c->h = MAX (h, 16);
}

void
thumb_cache_set_visible (ThumbCache *c, gboolean visible)
{
  GHashTableIter it;
  gpointer v;

  if (c->visible == visible)
    return;
  c->visible = visible;
  if (c->timer)
    {
      g_source_remove (c->timer);
      c->timer = 0;
    }
  if (visible)
    {
      /* Opening the overview: refresh everything that can be captured. */
      g_hash_table_iter_init (&it, c->entries);
      while (g_hash_table_iter_next (&it, NULL, &v))
        {
          ((Entry *) v)->dirty = TRUE;
          ((Entry *) v)->last_capture = 0;
        }
    }
  arm (c);
}

void
thumb_cache_track (ThumbCache *c, gulong xid)
{
  Entry *e;
  Damage d;
  gint err;

  if (c == NULL || g_hash_table_contains (c->entries, GSIZE_TO_POINTER (xid)))
    return;
  gdk_x11_display_error_trap_push (c->gdisp);
  d = XDamageCreate (c->dpy, xid, XDamageReportNonEmpty);
  err = gdk_x11_display_error_trap_pop (c->gdisp);
  if (err != 0)
    return; /* window already gone */

  e = g_new0 (Entry, 1);
  e->c = c;
  e->xid = xid;
  e->damage = d;
  e->dirty = TRUE;          /* take an initial snapshot */
  g_hash_table_insert (c->entries, GSIZE_TO_POINTER (xid), e);
  arm (c);
}

void
thumb_cache_untrack (ThumbCache *c, gulong xid)
{
  if (c != NULL)
    g_hash_table_remove (c->entries, GSIZE_TO_POINTER (xid));
}

cairo_surface_t *
thumb_cache_get (ThumbCache *c, gulong xid)
{
  Entry *e;
  if (c == NULL)
    return NULL;
  e = g_hash_table_lookup (c->entries, GSIZE_TO_POINTER (xid));
  return e ? e->thumb : NULL;
}
