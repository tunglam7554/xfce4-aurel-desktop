#ifndef WINDOW_H
#define WINDOW_H

#define WNCK_I_KNOW_THIS_IS_UNSTABLE 1
#include <gtk/gtk.h>
#include <libwnck/libwnck.h>

typedef struct _WindowGrid WindowGrid;

/* Window previews/geometry changed: workspace card previews should redraw. */
typedef void (*WindowChangedFunc) (gpointer data);

/* Called right before a window is activated from the overview. */
typedef void (*WindowActivatedFunc) (gpointer data);

WindowGrid *window_grid_new             (WindowActivatedFunc cb, gpointer data);
GtkWidget  *window_grid_widget          (WindowGrid *g);
void        window_grid_set_thumb_width (WindowGrid *g, gint width,
                                         gint viewport_width);
/* Overview shown/hidden: switches previews between fast and idle refresh. */
void        window_grid_set_visible     (WindowGrid *g, gboolean visible);
/* Show the windows that belong to this workspace. */
void        window_grid_show_workspace  (WindowGrid *g, WnckWorkspace *ws);
void        window_grid_free            (WindowGrid *g);

void        window_grid_set_changed_cb  (WindowGrid *g, WindowChangedFunc cb, gpointer data);
/* Miniature of a desktop for its workspace card. FALSE if it has no windows. */
gboolean    window_grid_draw_workspace  (WindowGrid *g, cairo_t *cr, gint ws_index,
                                         gint w, gint h);

/* Keyboard navigation (arrow keys). */
gboolean    window_grid_has_focus       (WindowGrid *g);
gboolean    window_grid_focus_first     (WindowGrid *g);
/* TRUE if handled; FALSE for Up from the first row (caller goes to the strip). */
gboolean    window_grid_navigate        (WindowGrid *g, GtkDirectionType dir);

/* Run/clear a window activation deferred until overview close finishes. */
gboolean    window_grid_run_pending_activate   (WindowGrid *g);
void        window_grid_clear_pending_activate (WindowGrid *g);

#endif
