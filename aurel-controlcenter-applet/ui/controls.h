#ifndef CC_CONTROLS_H
#define CC_CONTROLS_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* Lowest brightness the applet will set, so the screen never goes black. */
#define CC_BRIGHTNESS_MIN_PERCENT 5

/* Same limit in hardware units, rounded up so that panels with only a few
 * levels never end up at 0. */
static inline gint
cc_brightness_min_level (gint max_level)
{
  return (gint) MAX (1, ((gint64) max_level * CC_BRIGHTNESS_MIN_PERCENT + 99) / 100);
}

GtkWidget *cc_controls_new     (void);
void       cc_controls_refresh (GtkWidget *controls);

G_END_DECLS
#endif
