#ifndef WORKSPACE_H
#define WORKSPACE_H

#define WNCK_I_KNOW_THIS_IS_UNSTABLE 1
#include <gtk/gtk.h>
#include <libwnck/libwnck.h>

typedef struct _WorkspaceStrip WorkspaceStrip;

/* Draw the contents of workspace `index` into its card preview (size w x h).
 * Return FALSE if there is nothing to show (empty desktop placeholder). */
typedef gboolean (*WorkspacePreviewFunc) (cairo_t *cr, gint index, gint w, gint h,
                                          gpointer data);

/* Called when the previewed (selected) workspace changes. */
typedef void (*WorkspaceSelectedFunc)  (WnckWorkspace *ws, gpointer data);
/* Called after a workspace was activated (double-click). */
typedef void (*WorkspaceActivatedFunc) (gpointer data);

WorkspaceStrip *workspace_strip_new    (WorkspaceSelectedFunc sel_cb,
                                        WorkspaceActivatedFunc act_cb,
                                        gpointer data);
GtkWidget      *workspace_strip_widget (WorkspaceStrip *strip);
/* Rebuild cards at the given width and select the active workspace. */
void            workspace_strip_reset  (WorkspaceStrip *strip, gint card_width);
void            workspace_strip_set_monitor (WorkspaceStrip *strip, gint monitor);
/* Wallpaper of a workspace, decoded once at a reduced size (longest side
 * <= max_dim) and cached. The surface is BORROWED from the cache: take a
 * reference (cairo_surface_reference) if you keep it. NULL if none. */
cairo_surface_t *workspace_strip_wallpaper (WorkspaceStrip *strip,
                                            gint index, gint max_dim);
void            workspace_strip_activate_selected (WorkspaceStrip *strip);
void            workspace_strip_free   (WorkspaceStrip *strip);

void            workspace_strip_set_preview_func (WorkspaceStrip *strip,
                                                  WorkspacePreviewFunc fn,
                                                  gpointer data);
void            workspace_strip_queue_redraw     (WorkspaceStrip *strip);

/* Keyboard navigation (arrow keys). */
gboolean        workspace_strip_has_focus        (WorkspaceStrip *strip);
void            workspace_strip_focus_selected   (WorkspaceStrip *strip);
/* Left/Right move between cards and select them; returns TRUE if handled. */
gboolean        workspace_strip_navigate         (WorkspaceStrip *strip,
                                                  GtkDirectionType dir);

#endif
