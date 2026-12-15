#include "bt-popup.h"
#include "../core/bt-constants.h"
#include "../core/bt-log.h"

typedef struct _BtRow BtRow;

struct _BtPopup
{
  BtClient       *client;
  GtkWidget      *window;
  GtkWidget      *header_icon, *power_spinner, *power_switch;
  GtkWidget      *list;
  GtkWidget      *empty_icon, *empty_title, *empty_hint;
  GtkWidget      *scan_btn, *scan_spinner, *status_label, *settings_btn;
  GHashTable     *rows;                 /* path -> BtRow* */
  GtkCssProvider *css;
  gboolean        syncing;
  guint           status_timeout;
};

struct _BtRow
{
  BtPopup   *popup;
  gchar     *path;
  gchar     *name;
  gboolean   connected, paired, visible_flag;
  GtkWidget *row, *icon, *name_label, *status_label, *signal, *spinner;
  GtkWidget *pair_btn, *action_btn;
};

/* ------------------------------------------------------------------ helpers */

static void
set_icon (GtkWidget *image, gint pixel_size, const gchar *const *names)
{
  GIcon *icon = g_themed_icon_new_from_names ((gchar **) names, -1);
  gtk_image_set_from_gicon (GTK_IMAGE (image), icon, GTK_ICON_SIZE_BUTTON);
  gtk_image_set_pixel_size (GTK_IMAGE (image), pixel_size);
  g_object_unref (icon);
}

static void
set_icon1 (GtkWidget *image, gint pixel_size, const gchar *name, const gchar *fallback)
{
  const gchar *names[] = { name, fallback, "bluetooth-symbolic", NULL };
  set_icon (image, pixel_size, names);
}

static GtkWidget *
icon_button (const gchar *name, const gchar *fallback, const gchar *tooltip)
{
  GtkWidget *b = gtk_button_new ();
  GtkWidget *img = gtk_image_new ();

  set_icon1 (img, BT_ACTION_ICON_SIZE, name, fallback);
  gtk_container_add (GTK_CONTAINER (b), img);
  gtk_button_set_relief (GTK_BUTTON (b), GTK_RELIEF_NONE);
  gtk_widget_set_size_request (b, BT_ICON_BUTTON_SIZE, BT_ICON_BUTTON_SIZE);
  gtk_widget_set_halign (b, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (b, GTK_ALIGN_CENTER);
  gtk_widget_set_focus_on_click (b, FALSE);
  gtk_widget_set_tooltip_text (b, tooltip);
  gtk_style_context_add_class (gtk_widget_get_style_context (b), "bt-icon-btn");
  return b;
}

static void
button_set_icon (GtkWidget *button, const gchar *name, const gchar *fallback)
{
  set_icon1 (gtk_bin_get_child (GTK_BIN (button)), BT_ACTION_ICON_SIZE, name, fallback);
}

static void
add_class (GtkWidget *w, const gchar *c)
{
  gtk_style_context_add_class (gtk_widget_get_style_context (w), c);
}

static void
toggle_class (GtkWidget *w, const gchar *c, gboolean on)
{
  GtkStyleContext *sc = gtk_widget_get_style_context (w);
  if (on)
    gtk_style_context_add_class (sc, c);
  else
    gtk_style_context_remove_class (sc, c);
}

static GtkWidget *
label_new (const gchar *text, const gchar *css_class)
{
  GtkWidget *l = gtk_label_new (text);
  gtk_label_set_xalign (GTK_LABEL (l), 0.0f);
  gtk_label_set_ellipsize (GTK_LABEL (l), PANGO_ELLIPSIZE_END);
  gtk_label_set_max_width_chars (GTK_LABEL (l), 1);   /* min width ~0: never widens the popup */
  if (css_class != NULL)
    add_class (l, css_class);
  return l;
}

/* BlueZ "Icon" hint -> symbolic icon name */
static const gchar *
device_icon_name (const gchar *hint)
{
  static const struct { const gchar *hint, *icon; } map[] = {
    { "audio-headphones", "audio-headphones-symbolic" },
    { "audio-headset",    "audio-headset-symbolic" },
    { "audio-card",       "audio-speakers-symbolic" },
    { "input-keyboard",   "input-keyboard-symbolic" },
    { "input-mouse",      "input-mouse-symbolic" },
    { "input-gaming",     "input-gaming-symbolic" },
    { "input-tablet",     "input-tablet-symbolic" },
    { "phone",            "phone-symbolic" },
    { "computer",         "computer-symbolic" },
    { "printer",          "printer-symbolic" },
    { "camera-photo",     "camera-photo-symbolic" },
    { "camera-video",     "camera-video-symbolic" },
    { "video-display",    "video-display-symbolic" },
  };
  guint i;

  if (hint != NULL)
    for (i = 0; i < G_N_ELEMENTS (map); i++)
      if (g_str_equal (hint, map[i].hint))
        return map[i].icon;
  return "bluetooth-active-symbolic";
}

static const gchar *
signal_icon_name (gint rssi)
{
  if (rssi >= -55) return "network-wireless-signal-excellent-symbolic";
  if (rssi >= -67) return "network-wireless-signal-good-symbolic";
  if (rssi >= -80) return "network-wireless-signal-ok-symbolic";
  return "network-wireless-signal-weak-symbolic";
}

/* ------------------------------------------------------------------ rows */

static void
bt_row_free (BtRow *r)
{
  g_free (r->path);
  g_free (r->name);
  g_free (r);
}

static void
on_action_clicked (GtkButton *b, BtRow *r)
{
  if (r->connected)
    bt_client_disconnect_device (r->popup->client, r->path);
  else
    bt_client_connect_device (r->popup->client, r->path);
}

static void
on_pair_clicked (GtkButton *b, BtRow *r)
{
  bt_client_pair_device (r->popup->client, r->path);
}

static BtRow *
row_create (BtPopup *p, const BtDevice *d)
{
  BtRow *r = g_new0 (BtRow, 1);
  GtkWidget *box, *text, *actions;

  r->popup = p;
  r->path = g_strdup (d->path);

  r->row = gtk_list_box_row_new ();
  gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (r->row), FALSE);
  gtk_list_box_row_set_selectable (GTK_LIST_BOX_ROW (r->row), FALSE);
  add_class (r->row, "bt-row");
  g_object_set_data (G_OBJECT (r->row), "bt-row", r);

  box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, BT_SPACING + 2);
  gtk_widget_set_size_request (box, -1, BT_ROW_HEIGHT);
  gtk_container_add (GTK_CONTAINER (r->row), box);

  r->icon = gtk_image_new ();
  gtk_widget_set_size_request (r->icon, BT_DEVICE_ICON_SIZE, BT_DEVICE_ICON_SIZE);
  gtk_box_pack_start (GTK_BOX (box), r->icon, FALSE, FALSE, 0);

  text = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_valign (text, GTK_ALIGN_CENTER);
  r->name_label = label_new ("", "bt-name");
  r->status_label = label_new ("", "bt-status");
  gtk_box_pack_start (GTK_BOX (text), r->name_label, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (text), r->status_label, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (box), text, TRUE, TRUE, 0);

  r->signal = gtk_image_new ();
  gtk_widget_set_size_request (r->signal, BT_SIGNAL_ICON_SIZE, BT_SIGNAL_ICON_SIZE);
  gtk_box_pack_start (GTK_BOX (box), r->signal, FALSE, FALSE, 0);

  /* Fixed-width action area: names can never run under the buttons. */
  actions = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, BT_SPACING);
  gtk_widget_set_size_request (actions, BT_ACTION_AREA_WIDTH, -1);
  r->spinner = gtk_spinner_new ();
  gtk_widget_set_size_request (r->spinner, BT_SPINNER_SIZE, BT_SPINNER_SIZE);
  gtk_widget_set_valign (r->spinner, GTK_ALIGN_CENTER);
  r->pair_btn = icon_button ("security-high-symbolic", "dialog-password-symbolic", _("Pair"));
  r->action_btn = icon_button ("network-connect-symbolic", "list-add-symbolic", _("Connect"));
  gtk_box_pack_start (GTK_BOX (actions), r->spinner, FALSE, FALSE, 0);
  gtk_box_pack_end (GTK_BOX (actions), r->action_btn, FALSE, FALSE, 0);
  gtk_box_pack_end (GTK_BOX (actions), r->pair_btn, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (box), actions, FALSE, FALSE, 0);

  g_signal_connect (r->action_btn, "clicked", G_CALLBACK (on_action_clicked), r);
  g_signal_connect (r->pair_btn, "clicked", G_CALLBACK (on_pair_clicked), r);

  gtk_widget_show_all (r->row);
  return r;
}

/* Returns TRUE if anything that affects sorting / sections / filtering changed. */
static gboolean
row_update (BtRow *r, const BtDevice *d)
{
  gboolean busy = d->op == BT_DEVICE_OP_CONNECTING || d->op == BT_DEVICE_OP_DISCONNECTING ||
                  d->op == BT_DEVICE_OP_PAIRING;
  gboolean failed = d->op == BT_DEVICE_OP_FAILED;
  gboolean vis = d->has_name || d->paired || d->connected;
  gboolean sort_changed = (r->connected != d->connected || r->paired != d->paired ||
                           r->visible_flag != vis || g_strcmp0 (r->name, d->name) != 0);
  const gchar *status;
  gchar *tip;

  r->connected = d->connected;
  r->paired = d->paired;
  r->visible_flag = vis;
  if (g_strcmp0 (r->name, d->name) != 0)
    {
      g_free (r->name);
      r->name = g_strdup (d->name);
    }

  gtk_label_set_text (GTK_LABEL (r->name_label), d->name);
  tip = g_strdup_printf ("%s\n%s", d->name, d->address ? d->address : "");
  gtk_widget_set_tooltip_text (r->row, tip);
  g_free (tip);

  set_icon1 (r->icon, BT_DEVICE_ICON_SIZE, device_icon_name (d->icon), "bluetooth-active-symbolic");

  switch (d->op)
    {
    case BT_DEVICE_OP_CONNECTING:    status = _("Connecting…"); break;
    case BT_DEVICE_OP_DISCONNECTING: status = _("Disconnecting…"); break;
    case BT_DEVICE_OP_PAIRING:       status = _("Pairing…"); break;
    case BT_DEVICE_OP_FAILED:        status = d->error ? d->error : _("Connection failed"); break;
    default:
      status = d->connected ? _("Connected") : d->paired ? _("Paired") : _("Available");
    }
  gtk_label_set_text (GTK_LABEL (r->status_label), status);
  gtk_widget_set_tooltip_text (r->status_label, status);

  toggle_class (r->row, "bt-row-connected", d->connected && !busy && !failed);
  toggle_class (r->row, "bt-row-busy", busy);
  toggle_class (r->row, "bt-row-failed", failed);

  /* Signal strength: slot always reserved (opacity) so alignment never shifts. */
  gtk_widget_set_opacity (r->signal, d->has_rssi ? 1.0 : 0.0);
  if (d->has_rssi)
    {
      gchar *t = g_strdup_printf (_("Signal: %d dBm"), d->rssi);
      set_icon1 (r->signal, BT_SIGNAL_ICON_SIZE, signal_icon_name (d->rssi), "network-wireless-symbolic");
      gtk_widget_set_tooltip_text (r->signal, t);
      g_free (t);
    }

  if (d->connected)
    {
      button_set_icon (r->action_btn, "network-disconnect-symbolic", "list-remove-symbolic");
      gtk_widget_set_tooltip_text (r->action_btn, _("Disconnect"));
    }
  else
    {
      button_set_icon (r->action_btn, "network-connect-symbolic", "list-add-symbolic");
      gtk_widget_set_tooltip_text (r->action_btn, d->paired ? _("Connect") : _("Pair and connect"));
    }

  gtk_widget_set_sensitive (r->action_btn, !busy);
  gtk_widget_set_sensitive (r->pair_btn, !busy && !d->paired);
  gtk_widget_set_opacity (r->pair_btn, d->paired ? 0.0 : 1.0);
  gtk_widget_set_can_focus (r->pair_btn, !d->paired);

  if (busy)
    gtk_spinner_start (GTK_SPINNER (r->spinner));
  else
    gtk_spinner_stop (GTK_SPINNER (r->spinner));
  gtk_widget_set_opacity (r->spinner, busy ? 1.0 : 0.0);

  return sort_changed;
}

static void
list_invalidate (BtPopup *p)
{
  gtk_list_box_invalidate_filter (GTK_LIST_BOX (p->list));
  gtk_list_box_invalidate_sort (GTK_LIST_BOX (p->list));
  gtk_list_box_invalidate_headers (GTK_LIST_BOX (p->list));
}

static gint
sort_func (GtkListBoxRow *a, GtkListBoxRow *b, gpointer data)
{
  BtRow *ra = g_object_get_data (G_OBJECT (a), "bt-row");
  BtRow *rb = g_object_get_data (G_OBJECT (b), "bt-row");
  gint c;

  if (ra->connected != rb->connected)
    return ra->connected ? -1 : 1;
  if (ra->paired != rb->paired)
    return ra->paired ? -1 : 1;
  c = g_utf8_collate (ra->name, rb->name);
  return c != 0 ? c : g_strcmp0 (ra->path, rb->path);
}

static gboolean
filter_func (GtkListBoxRow *row, gpointer data)
{
  BtPopup *p = data;
  BtRow *r = g_object_get_data (G_OBJECT (row), "bt-row");

  return bt_client_get_availability (p->client) == BT_AVAILABILITY_READY &&
         bt_client_get_powered (p->client) && r->visible_flag;
}

static void
header_func (GtkListBoxRow *row, GtkListBoxRow *before, gpointer data)
{
  BtRow *r = g_object_get_data (G_OBJECT (row), "bt-row");
  BtRow *b = before ? g_object_get_data (G_OBJECT (before), "bt-row") : NULL;

  if (b == NULL || b->connected != r->connected)
    {
      GtkWidget *h = label_new (r->connected ? _("Connected devices") : _("Available devices"),
                                "bt-section");
      gtk_widget_show (h);
      gtk_list_box_row_set_header (row, h);
    }
  else
    gtk_list_box_row_set_header (row, NULL);
}

/* ------------------------------------------------------------------ client events */

static void
on_device_added (BtClient *c, const BtDevice *d, BtPopup *p)
{
  BtRow *r = row_create (p, d);

  g_hash_table_insert (p->rows, g_strdup (d->path), r);
  row_update (r, d);
  gtk_list_box_insert (GTK_LIST_BOX (p->list), r->row, -1);
  list_invalidate (p);
}

static void
on_device_changed (BtClient *c, const BtDevice *d, BtPopup *p)
{
  BtRow *r = g_hash_table_lookup (p->rows, d->path);

  if (r != NULL && row_update (r, d))
    list_invalidate (p);
}

static void
on_device_removed (BtClient *c, const gchar *path, BtPopup *p)
{
  BtRow *r = g_hash_table_lookup (p->rows, path);

  if (r != NULL)
    {
      GtkWidget *w = r->row;
      g_hash_table_remove (p->rows, path);
      gtk_widget_destroy (w);
      list_invalidate (p);
    }
}

static void
update_status_label (BtPopup *p)
{
  /* Only called when no transient error is showing. */
  toggle_class (p->status_label, "bt-error", FALSE);
  gtk_label_set_text (GTK_LABEL (p->status_label),
                      bt_client_get_discovering (p->client) ? _("Scanning…") : "");
}

static gboolean
status_timeout_cb (gpointer data)
{
  BtPopup *p = data;

  p->status_timeout = 0;
  update_status_label (p);
  return G_SOURCE_REMOVE;
}

static void
on_error (BtClient *c, const gchar *message, BtPopup *p)
{
  if (p->status_timeout != 0)
    g_source_remove (p->status_timeout);
  toggle_class (p->status_label, "bt-error", TRUE);
  gtk_label_set_text (GTK_LABEL (p->status_label), message);
  gtk_widget_set_tooltip_text (p->status_label, message);
  p->status_timeout = g_timeout_add_seconds (BT_STATUS_RESET_SECONDS, status_timeout_cb, p);
}

static void
on_adapter_changed (BtClient *c, BtPopup *p)
{
  BtAvailability av = bt_client_get_availability (c);
  gboolean ready = av == BT_AVAILABILITY_READY;
  gboolean powered = ready && bt_client_get_powered (c);
  gboolean busy = bt_client_is_power_busy (c);
  gboolean ours = bt_client_is_scanning_by_us (c);
  gboolean discovering = powered && bt_client_get_discovering (c);
  const gchar *title, *hint = "";

  p->syncing = TRUE;
  gtk_switch_set_active (GTK_SWITCH (p->power_switch), powered);
  gtk_switch_set_state (GTK_SWITCH (p->power_switch), powered);
  p->syncing = FALSE;
  gtk_widget_set_sensitive (p->power_switch, ready && !busy);
  gtk_widget_set_tooltip_text (p->power_switch, powered ? _("Turn Bluetooth off") : _("Turn Bluetooth on"));

  if (busy)
    gtk_spinner_start (GTK_SPINNER (p->power_spinner));
  else
    gtk_spinner_stop (GTK_SPINNER (p->power_spinner));
  gtk_widget_set_opacity (p->power_spinner, busy ? 1.0 : 0.0);

  set_icon1 (p->header_icon, BT_HEADER_ICON_SIZE,
             powered ? "bluetooth-active-symbolic" : "bluetooth-disabled-symbolic",
             "bluetooth-symbolic");

  /* Scan button: fixed place, only its state changes. */
  gtk_widget_set_sensitive (p->scan_btn, powered && !busy);
  toggle_class (p->scan_btn, "bt-active", ours);
  gtk_widget_set_tooltip_text (p->scan_btn, ours ? _("Stop scanning") : _("Scan for devices"));
  if (discovering)
    gtk_spinner_start (GTK_SPINNER (p->scan_spinner));
  else
    gtk_spinner_stop (GTK_SPINNER (p->scan_spinner));
  gtk_widget_set_opacity (p->scan_spinner, discovering ? 1.0 : 0.0);
  if (p->status_timeout == 0)
    update_status_label (p);

  /* Empty-state wording (the placeholder shows when no row passes the filter). */
  if (av == BT_AVAILABILITY_NO_SERVICE)
    title = _("Bluetooth service unavailable");
  else if (av == BT_AVAILABILITY_NO_ADAPTER)
    title = _("No Bluetooth adapter found");
  else if (!powered)
    title = _("Bluetooth is turned off");
  else
    {
      title = _("No devices found");
      hint = _("Use the scan button to look for nearby devices");
    }
  set_icon1 (p->empty_icon, BT_EMPTY_ICON_SIZE,
             powered ? "bluetooth-active-symbolic" : "bluetooth-disabled-symbolic",
             "bluetooth-symbolic");
  gtk_label_set_text (GTK_LABEL (p->empty_title), title);
  gtk_label_set_text (GTK_LABEL (p->empty_hint), hint);

  list_invalidate (p);
}

/* ------------------------------------------------------------------ user input */

static gboolean
on_switch_state_set (GtkSwitch *sw, gboolean state, BtPopup *p)
{
  if (p->syncing)
    return FALSE;                       /* programmatic sync: let GTK apply it */
  bt_client_set_powered (p->client, state);
  return TRUE;                          /* real state follows the adapter, not the click */
}

static void
on_scan_clicked (GtkButton *b, BtPopup *p)
{
  if (bt_client_is_scanning_by_us (p->client))
    bt_client_stop_discovery (p->client);
  else
    bt_client_start_discovery (p->client);
}

static void
on_settings_clicked (GtkButton *b, BtPopup *p)
{
  GError *error = NULL;
  const gchar *argv[] = { "blueman-manager", NULL };

  gtk_widget_hide (p->window);
  if (!g_spawn_async (NULL, (gchar **) argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, &error))
    {
      bt_warn ("could not launch Bluetooth settings: %s", error->message);
      g_error_free (error);
    }
}

static gboolean
on_key_press (GtkWidget *w, GdkEventKey *e, BtPopup *p)
{
  if (e->keyval == GDK_KEY_Escape)
    {
      gtk_widget_hide (w);
      return TRUE;
    }
  return FALSE;
}

static gboolean
on_focus_out (GtkWidget *w, GdkEventFocus *e, BtPopup *p)
{
  gtk_widget_hide (w);
  return FALSE;
}

/* Releasing resources when closed: stop OUR discovery session only. */
static void
on_hide (GtkWidget *w, BtPopup *p)
{
  bt_client_stop_discovery (p->client);
}

/* ------------------------------------------------------------------ construction */

static GtkWidget *
build_empty_state (BtPopup *p)
{
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, BT_SPACING);

  gtk_widget_set_valign (box, GTK_ALIGN_CENTER);
  gtk_widget_set_halign (box, GTK_ALIGN_FILL);
  gtk_widget_set_margin_top (box, 48);
  p->empty_icon = gtk_image_new ();
  add_class (p->empty_icon, "bt-empty-icon");
  p->empty_title = gtk_label_new ("");
  p->empty_hint = gtk_label_new ("");
  gtk_label_set_justify (GTK_LABEL (p->empty_title), GTK_JUSTIFY_CENTER);
  gtk_label_set_justify (GTK_LABEL (p->empty_hint), GTK_JUSTIFY_CENTER);
  gtk_label_set_line_wrap (GTK_LABEL (p->empty_title), TRUE);
  gtk_label_set_line_wrap (GTK_LABEL (p->empty_hint), TRUE);
  gtk_label_set_max_width_chars (GTK_LABEL (p->empty_title), 28);
  gtk_label_set_max_width_chars (GTK_LABEL (p->empty_hint), 28);
  add_class (p->empty_title, "bt-empty-title");
  add_class (p->empty_hint, "bt-empty-hint");
  gtk_box_pack_start (GTK_BOX (box), p->empty_icon, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (box), p->empty_title, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (box), p->empty_hint, FALSE, FALSE, 0);
  gtk_widget_show_all (box);
  return box;
}

BtPopup *
bt_popup_new (BtClient *client)
{
  BtPopup *p = g_new0 (BtPopup, 1);
  GtkWidget *root, *header, *title, *scroll, *footer, *placeholder;
  GdkScreen *screen;
  GdkVisual *rgba;
  GList *l, *devices;

  p->client = g_object_ref (client);
  p->rows = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, (GDestroyNotify) bt_row_free);

  p->css = gtk_css_provider_new ();
  gtk_css_provider_load_from_resource (p->css, "/org/xfce/bluetooth-applet/style.css");
  gtk_style_context_add_provider_for_screen (gdk_screen_get_default (), GTK_STYLE_PROVIDER (p->css),
                                             GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

  /* Window: undecorated, fixed size. */
  p->window = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title (GTK_WINDOW (p->window), "Bluetooth");
  gtk_window_set_decorated (GTK_WINDOW (p->window), FALSE);
  gtk_window_set_resizable (GTK_WINDOW (p->window), FALSE);
  gtk_window_set_skip_taskbar_hint (GTK_WINDOW (p->window), TRUE);
  gtk_window_set_skip_pager_hint (GTK_WINDOW (p->window), TRUE);
  gtk_window_set_keep_above (GTK_WINDOW (p->window), TRUE);
  gtk_window_set_type_hint (GTK_WINDOW (p->window), GDK_WINDOW_TYPE_HINT_POPUP_MENU);
  gtk_window_set_default_size (GTK_WINDOW (p->window), BT_POPUP_WIDTH, BT_POPUP_HEIGHT);
  gtk_widget_set_size_request (p->window, BT_POPUP_WIDTH, BT_POPUP_HEIGHT);
  add_class (p->window, "bt-window");

  screen = gtk_widget_get_screen (p->window);
  rgba = gdk_screen_get_rgba_visual (screen);
  if (rgba != NULL && gdk_screen_is_composited (screen))
    {
      gtk_widget_set_visual (p->window, rgba);
      gtk_widget_set_app_paintable (p->window, TRUE);
      add_class (p->window, "bt-composited");
    }

  root = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  add_class (root, "bt-popup");
  gtk_container_add (GTK_CONTAINER (p->window), root);

  /* --- header (fixed) */
  header = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, BT_SPACING + 4);
  add_class (header, "bt-header");
  gtk_widget_set_size_request (header, -1, BT_HEADER_HEIGHT);
  p->header_icon = gtk_image_new ();
  title = label_new (_("Bluetooth"), "bt-title");
  p->power_spinner = gtk_spinner_new ();
  gtk_widget_set_size_request (p->power_spinner, BT_SPINNER_SIZE, BT_SPINNER_SIZE);
  gtk_widget_set_valign (p->power_spinner, GTK_ALIGN_CENTER);
  p->power_switch = gtk_switch_new ();
  gtk_widget_set_valign (p->power_switch, GTK_ALIGN_CENTER);
  gtk_box_pack_start (GTK_BOX (header), p->header_icon, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (header), title, TRUE, TRUE, 0);
  gtk_box_pack_start (GTK_BOX (header), p->power_spinner, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (header), p->power_switch, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (root), header, FALSE, FALSE, 0);

  /* --- scrollable list (the only part that scrolls) */
  scroll = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_overlay_scrolling (GTK_SCROLLED_WINDOW (scroll), TRUE);
  gtk_widget_set_vexpand (scroll, TRUE);
  p->list = gtk_list_box_new ();
  add_class (p->list, "bt-list");
  gtk_list_box_set_selection_mode (GTK_LIST_BOX (p->list), GTK_SELECTION_NONE);
  gtk_list_box_set_sort_func (GTK_LIST_BOX (p->list), sort_func, NULL, NULL);
  gtk_list_box_set_filter_func (GTK_LIST_BOX (p->list), filter_func, p, NULL);
  gtk_list_box_set_header_func (GTK_LIST_BOX (p->list), header_func, NULL, NULL);
  placeholder = build_empty_state (p);
  gtk_list_box_set_placeholder (GTK_LIST_BOX (p->list), placeholder);
  gtk_container_add (GTK_CONTAINER (scroll), p->list);
  gtk_box_pack_start (GTK_BOX (root), scroll, TRUE, TRUE, 0);

  /* --- footer (fixed) */
  footer = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, BT_SPACING);
  add_class (footer, "bt-footer");
  gtk_widget_set_size_request (footer, -1, BT_FOOTER_HEIGHT);
  p->scan_btn = icon_button ("view-refresh-symbolic", "view-refresh", _("Scan for devices"));
  p->scan_spinner = gtk_spinner_new ();
  gtk_widget_set_size_request (p->scan_spinner, BT_SPINNER_SIZE, BT_SPINNER_SIZE);
  gtk_widget_set_valign (p->scan_spinner, GTK_ALIGN_CENTER);
  p->status_label = label_new ("", "bt-footer-label");
  p->settings_btn = icon_button ("preferences-system-symbolic", "emblem-system-symbolic",
                                 _("Bluetooth settings"));
  gtk_widget_set_sensitive (p->settings_btn, g_find_program_in_path ("blueman-manager") != NULL);
  gtk_box_pack_start (GTK_BOX (footer), p->scan_btn, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (footer), p->scan_spinner, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (footer), p->status_label, TRUE, TRUE, 0);
  gtk_box_pack_end (GTK_BOX (footer), p->settings_btn, FALSE, FALSE, 0);
  gtk_box_pack_end (GTK_BOX (root), footer, FALSE, FALSE, 0);

  gtk_widget_show_all (root);

  g_signal_connect (p->power_switch, "state-set", G_CALLBACK (on_switch_state_set), p);
  g_signal_connect (p->scan_btn, "clicked", G_CALLBACK (on_scan_clicked), p);
  g_signal_connect (p->settings_btn, "clicked", G_CALLBACK (on_settings_clicked), p);
  g_signal_connect (p->window, "key-press-event", G_CALLBACK (on_key_press), p);
  g_signal_connect (p->window, "focus-out-event", G_CALLBACK (on_focus_out), p);
  g_signal_connect (p->window, "hide", G_CALLBACK (on_hide), p);

  g_signal_connect (client, "adapter-changed", G_CALLBACK (on_adapter_changed), p);
  g_signal_connect (client, "device-added", G_CALLBACK (on_device_added), p);
  g_signal_connect (client, "device-changed", G_CALLBACK (on_device_changed), p);
  g_signal_connect (client, "device-removed", G_CALLBACK (on_device_removed), p);
  g_signal_connect (client, "error", G_CALLBACK (on_error), p);

  /* Initial sync with whatever the client already knows. */
  devices = bt_client_get_devices (client);
  for (l = devices; l != NULL; l = l->next)
    on_device_added (client, l->data, p);
  g_list_free (devices);
  on_adapter_changed (client, p);

  return p;
}

GtkWidget *
bt_popup_get_window (BtPopup *p)
{
  return p->window;
}

void
bt_popup_free (BtPopup *p)
{
  g_signal_handlers_disconnect_by_data (p->client, p);
  if (p->status_timeout != 0)
    g_source_remove (p->status_timeout);
  g_signal_handlers_disconnect_by_data (p->window, p);
  gtk_widget_destroy (p->window);
  g_hash_table_unref (p->rows);
  gtk_style_context_remove_provider_for_screen (gdk_screen_get_default (), GTK_STYLE_PROVIDER (p->css));
  g_object_unref (p->css);
  g_object_unref (p->client);
  g_free (p);
}
