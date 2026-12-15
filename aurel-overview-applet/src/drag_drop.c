#include "drag_drop.h"
#include <stdlib.h>

#define DND_TARGET "application/x-workspace-overview-window"

static gboolean active = FALSE;
static gulong   active_xid = 0;

static const GtkTargetEntry targets[] = {
  { (gchar *) DND_TARGET, GTK_TARGET_SAME_APP, 0 }
};

typedef struct {
  DragAcceptFunc accept;
  DragDropFunc   drop;
  gpointer       data;
} Dest;

gboolean drag_drop_is_active  (void) { return active; }
gulong   drag_drop_active_xid (void) { return active_xid; }

/* ---------- source ---------- */

static void
on_drag_begin (GtkWidget *w, GdkDragContext *ctx, gpointer unused)
{
  (void) ctx; (void) unused;
  active = TRUE;
  active_xid = GPOINTER_TO_SIZE (g_object_get_data (G_OBJECT (w), "wso-dnd-xid"));
}

/* Also covers an aborted drag: GTK always ends the drag with drag-end. */
static void
on_drag_end (GtkWidget *w, GdkDragContext *ctx, gpointer unused)
{
  (void) w; (void) ctx; (void) unused;
  active = FALSE;
  active_xid = 0;
}

static void
on_source_destroy (GtkWidget *w, gpointer unused)
{
  (void) unused;
  if (active && active_xid == GPOINTER_TO_SIZE (g_object_get_data (G_OBJECT (w), "wso-dnd-xid")))
    {
      active = FALSE;
      active_xid = 0;
    }
}

static void
on_drag_data_get (GtkWidget *w, GdkDragContext *ctx, GtkSelectionData *sel,
                  guint info, guint time, gpointer unused)
{
  gchar *text = g_strdup_printf ("%lu",
      (gulong) GPOINTER_TO_SIZE (g_object_get_data (G_OBJECT (w), "wso-dnd-xid")));
  (void) ctx; (void) info; (void) time; (void) unused;
  gtk_selection_data_set (sel, gtk_selection_data_get_target (sel), 8,
                          (const guchar *) text, strlen (text));
  g_free (text);
}

void
drag_drop_source_attach (GtkWidget *widget, gulong xid)
{
  g_object_set_data (G_OBJECT (widget), "wso-dnd-xid", GSIZE_TO_POINTER (xid));
  gtk_drag_source_set (widget, GDK_BUTTON1_MASK, targets, G_N_ELEMENTS (targets),
                       GDK_ACTION_MOVE);
  g_signal_connect (widget, "drag-begin", G_CALLBACK (on_drag_begin), NULL);
  g_signal_connect (widget, "drag-end", G_CALLBACK (on_drag_end), NULL);
  g_signal_connect (widget, "drag-data-get", G_CALLBACK (on_drag_data_get), NULL);
  g_signal_connect (widget, "destroy", G_CALLBACK (on_source_destroy), NULL);
}

/* ---------- destination ---------- */

static void
set_hover (GtkWidget *w, gboolean on)
{
  GtkStyleContext *ctx = gtk_widget_get_style_context (w);
  if (on)
    gtk_style_context_add_class (ctx, "drop-target");
  else
    gtk_style_context_remove_class (ctx, "drop-target");
}

static gboolean
on_drag_motion (GtkWidget *w, GdkDragContext *ctx, gint x, gint y, guint time,
                Dest *d)
{
  gboolean ok = active && (d->accept == NULL || d->accept (active_xid, d->data));
  (void) x; (void) y;
  set_hover (w, ok);
  gdk_drag_status (ctx, ok ? GDK_ACTION_MOVE : 0, time);
  return TRUE;
}

static void
on_drag_leave (GtkWidget *w, GdkDragContext *ctx, guint time, Dest *d)
{
  (void) ctx; (void) time; (void) d;
  set_hover (w, FALSE);
}

static gboolean
on_drag_drop (GtkWidget *w, GdkDragContext *ctx, gint x, gint y, guint time,
              Dest *d)
{
  (void) x; (void) y; (void) d;
  if (!active)
    {
      set_hover (w, FALSE);
      gtk_drag_finish (ctx, FALSE, FALSE, time);
      return TRUE;
    }
  gtk_drag_get_data (w, ctx, gdk_atom_intern_static_string (DND_TARGET), time);
  return TRUE;
}

static void
on_drag_data_received (GtkWidget *w, GdkDragContext *ctx, gint x, gint y,
                       GtkSelectionData *sel, guint info, guint time, Dest *d)
{
  gboolean ok = FALSE;
  (void) x; (void) y; (void) info;

  set_hover (w, FALSE);
  if (gtk_selection_data_get_length (sel) > 0 && d->drop != NULL)
    {
      gulong xid = strtoul ((const gchar *) gtk_selection_data_get_data (sel), NULL, 10);
      ok = xid != 0 && d->drop (xid, d->data);
    }
  gtk_drag_finish (ctx, ok, FALSE, time);
}

void
drag_drop_dest_attach (GtkWidget *widget, DragAcceptFunc accept,
                       DragDropFunc drop, gpointer data)
{
  Dest *d = g_new0 (Dest, 1);

  d->accept = accept;
  d->drop = drop;
  d->data = data;
  g_object_set_data_full (G_OBJECT (widget), "wso-dnd-dest", d, g_free);
  gtk_drag_dest_set (widget, 0, targets, G_N_ELEMENTS (targets), GDK_ACTION_MOVE);
  g_signal_connect (widget, "drag-motion", G_CALLBACK (on_drag_motion), d);
  g_signal_connect (widget, "drag-leave", G_CALLBACK (on_drag_leave), d);
  g_signal_connect (widget, "drag-drop", G_CALLBACK (on_drag_drop), d);
  g_signal_connect (widget, "drag-data-received", G_CALLBACK (on_drag_data_received), d);
}
