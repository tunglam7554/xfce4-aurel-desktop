#include "ui/tile.h"

typedef struct {
  CcService *svc;
  GtkWidget *button, *stack, *icon, *spinner, *name, *sub;
} Tile;

static void
tile_refresh (CcService *s, gpointer data)
{
  Tile *t = data;
  GtkStyleContext *ctx = gtk_widget_get_style_context (t->button);
  const gchar *sub;
  const gchar *tip = NULL;
  gboolean avail = s->availability == CC_AVAIL_AVAILABLE;

  gtk_image_set_from_icon_name (GTK_IMAGE (t->icon),
                                s->enabled && avail ? s->icon_on : s->icon_off,
                                GTK_ICON_SIZE_LARGE_TOOLBAR);

  if (s->availability == CC_AVAIL_UNKNOWN)       sub = "…";
  else if (!avail)                               sub = "Unavailable";
  else if (s->busy)                              sub = "Working…";
  else if (s->error)                             sub = "Failed";
  else if (s->detail && *s->detail)               sub = s->detail;
  else                                           sub = s->enabled ? "On" : "Off";
  gtk_label_set_text (GTK_LABEL (t->sub), sub);

  if (s->error)            tip = s->error;
  else if (!avail)         tip = s->reason;
  else if (s->detail)      tip = s->detail;
  gtk_widget_set_tooltip_text (t->button, tip);

  if (s->busy)
    {
      gtk_stack_set_visible_child (GTK_STACK (t->stack), t->spinner);
      gtk_spinner_start (GTK_SPINNER (t->spinner));
    }
  else
    {
      gtk_spinner_stop (GTK_SPINNER (t->spinner));
      gtk_stack_set_visible_child (GTK_STACK (t->stack), t->icon);
    }

  if (s->enabled && avail) gtk_style_context_add_class (ctx, "active");
  else                     gtk_style_context_remove_class (ctx, "active");
  if (s->busy)             gtk_style_context_add_class (ctx, "busy");
  else                     gtk_style_context_remove_class (ctx, "busy");

  gtk_widget_set_sensitive (t->button, avail);
  gtk_widget_set_can_focus (t->button, avail);
}

static void
tile_clicked (GtkButton *b, gpointer data)
{
  Tile *t = data;
  if (t->svc->availability == CC_AVAIL_AVAILABLE && !t->svc->busy && t->svc->toggle)
    t->svc->toggle (t->svc);
}

static void
tile_free (gpointer data)
{
  Tile *t = data;
  if (t->svc->changed_data == t)
    {
      t->svc->changed_cb = NULL;
      t->svc->changed_data = NULL;
    }
  g_free (t);
}

GtkWidget *
cc_tile_new (CcService *svc)
{
  Tile *t = g_new0 (Tile, 1);
  GtkWidget *row, *texts;

  t->svc = svc;
  t->button = gtk_button_new ();
  gtk_style_context_add_class (gtk_widget_get_style_context (t->button), "cc-tile");
  gtk_widget_set_size_request (t->button, CC_TILE_WIDTH, CC_TILE_HEIGHT);
  gtk_widget_set_hexpand (t->button, FALSE);
  gtk_widget_set_vexpand (t->button, FALSE);
  gtk_button_set_relief (GTK_BUTTON (t->button), GTK_RELIEF_NONE);

  row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_container_add (GTK_CONTAINER (t->button), row);

  t->stack = gtk_stack_new ();
  t->icon = gtk_image_new ();
  gtk_image_set_pixel_size (GTK_IMAGE (t->icon), CC_ICON_SIZE); /* same size for every icon/theme */
  t->spinner = gtk_spinner_new ();
  gtk_widget_set_size_request (t->spinner, CC_ICON_SIZE, CC_ICON_SIZE);
  gtk_stack_add_named (GTK_STACK (t->stack), t->icon, "icon");
  gtk_stack_add_named (GTK_STACK (t->stack), t->spinner, "spinner");
  gtk_widget_set_size_request (t->stack, CC_ICON_SIZE, CC_ICON_SIZE);
  gtk_widget_set_halign (t->stack, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (t->stack, GTK_ALIGN_CENTER);
  gtk_stack_set_homogeneous (GTK_STACK (t->stack), TRUE);
  gtk_box_pack_start (GTK_BOX (row), t->stack, FALSE, FALSE, 0);

  texts = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_valign (texts, GTK_ALIGN_CENTER);
  t->name = gtk_label_new (svc->label);
  gtk_label_set_xalign (GTK_LABEL (t->name), 0);
  gtk_label_set_ellipsize (GTK_LABEL (t->name), PANGO_ELLIPSIZE_END);
  gtk_label_set_width_chars (GTK_LABEL (t->name), 12);
  gtk_label_set_max_width_chars (GTK_LABEL (t->name), 12);
  t->sub = gtk_label_new ("");
  gtk_label_set_xalign (GTK_LABEL (t->sub), 0);
  gtk_label_set_ellipsize (GTK_LABEL (t->sub), PANGO_ELLIPSIZE_END);
  gtk_label_set_width_chars (GTK_LABEL (t->sub), 12);
  gtk_label_set_max_width_chars (GTK_LABEL (t->sub), 12);
  gtk_style_context_add_class (gtk_widget_get_style_context (t->sub), "cc-tile-sub");
  gtk_box_pack_start (GTK_BOX (texts), t->name, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (texts), t->sub, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (row), texts, TRUE, TRUE, 0);

  g_signal_connect (t->button, "clicked", G_CALLBACK (tile_clicked), t);
  g_object_set_data_full (G_OBJECT (t->button), "cc-tile", t, tile_free);

  svc->changed_cb = tile_refresh;
  svc->changed_data = t;
  gtk_widget_show_all (t->button);
  tile_refresh (svc, t);
  return t->button;
}
