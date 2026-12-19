#ifndef THUMBNAIL_H
#define THUMBNAIL_H

#include <glib.h>
#include <cairo.h>

typedef struct _ThumbCache ThumbCache;

/* Called (on the GTK main loop) after a thumbnail was refreshed. */
typedef void (*ThumbUpdatedFunc) (gulong xid, gpointer data);

/* Returns NULL when XComposite (>= 0.2) or XDamage is unavailable, or the
 * display is not X11. Callers then fall back to icon-only previews. */
ThumbCache      *thumb_cache_new        (ThumbUpdatedFunc cb, gpointer data);
void             thumb_cache_free       (ThumbCache *c);
/* Size of the box thumbnails are fitted into (device pixels). */
void             thumb_cache_set_target (ThumbCache *c, gint w, gint h);
/* Visible: ~2 refreshes/s per window. Hidden: one every 30 s. */
void             thumb_cache_set_visible(ThumbCache *c, gboolean visible);
void             thumb_cache_track      (ThumbCache *c, gulong xid);
void             thumb_cache_untrack    (ThumbCache *c, gulong xid);
/* Cached thumbnail (owned by the cache, valid until the next refresh), or NULL. */
cairo_surface_t *thumb_cache_get        (ThumbCache *c, gulong xid);

#endif
