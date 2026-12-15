#ifndef DRAG_DROP_H
#define DRAG_DROP_H

#include <gtk/gtk.h>

/* Can the window with this X id be dropped on this target right now? */
typedef gboolean (*DragAcceptFunc) (gulong xid, gpointer data);
/* Perform the drop. Return TRUE if the request was issued. */
typedef gboolean (*DragDropFunc)   (gulong xid, gpointer data);

/* Make a window thumbnail draggable. Call BEFORE connecting the widget's own
 * button-press handler so the drag machinery sees the press first. */
void     drag_drop_source_attach (GtkWidget *widget, gulong xid);

/* Make a workspace card a drop target; it gets the "drop-target" CSS class
 * while a droppable window hovers over it. */
void     drag_drop_dest_attach   (GtkWidget *widget, DragAcceptFunc accept,
                                  DragDropFunc drop, gpointer data);

/* True while a window drag is in progress (UI rebuilds are postponed). */
gboolean drag_drop_is_active     (void);
gulong   drag_drop_active_xid    (void);

#endif
