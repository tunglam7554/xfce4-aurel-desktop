/* The Start Menu window: search, tab bar, application list, user + session footer. */
#include "menu.h"
#include "app-model.h"
#include "storage.h"
#include "session.h"
#include <string.h>
#include <math.h>
#include <glib/gstdio.h>

#define AVATAR_SIZE  42

typedef enum { VIEW_FAVORITES, VIEW_RECENT, VIEW_ALL, VIEW_CATEGORY } ViewKind;

struct _StartMenu {
  XfcePanelPlugin *plugin;
  Storage         *storage;
  AppModel        *model;
  GAppInfoMonitor *monitor;
  guint            reload_id;
  MenuSettings     settings;

  GtkWidget *window, *card, *avatar, *entry;
  GtkWidget *view_stack;
  GtkWidget *scrolled_list, *list, *placeholder_list;
  GtkWidget *scrolled_grid, *grid_wrapper, *grid_content, *placeholder_grid;
  GtkWidget *first_grid_flowbox;
  GtkWidget *hovered_grid_child;
  GtkWidget *tab_box, *tab_scroll;
  GtkWidget *tab_prev, *tab_next;   /* arrow buttons beside the tab bar */
  gdouble    tab_drag_start;
  gboolean   tab_dragging;
  gboolean   tab_hovered;           /* pointer is over the tab bar */
  gboolean   tab_follow_active;     /* FALSE once the user scrolls the bar */
  GtkWidget *btn_shutdown, *btn_logout;
  GPtrArray *tabs;                 /* GtkWidget* (buttons) */

  gdouble    tab_scroll_target;
  guint      tab_scroll_tick_id;

  ViewKind   view;
  gchar     *category;
  ViewKind   last_view;
  gchar     *last_category;
  gboolean   searching;
  gboolean   composited;

  gchar           *username;
  cairo_surface_t *avatar_surface;
  gboolean         avatar_tried;
  gchar           *avatar_path;
  gint64           avatar_mtime_sec;
  gint64           avatar_mtime_nsec;
  goffset          avatar_size;
  guint64          avatar_ino;
  gint             avatar_scale;

  gint64              last_hide_us;
  StartMenuHiddenFunc hidden_cb;
  gpointer            hidden_data;

  GtkWidget *context_menu;
  gboolean   context_menu_open;
};

static const gchar *CSS_FMT =
  "window.startmenu { background: transparent; margin: 0; padding: 0; }"
  ".startmenu-card { background-color: @theme_bg_color; color: @theme_fg_color;"
  "  border: 1px solid alpha(@borders, 0.8); border-radius: 0; margin: 0; box-shadow: none; }"
  ".composited .startmenu-card { margin: 0; border-radius: %dpx; background-clip: padding-box; box-shadow: none; }"
  ".startmenu-header { padding: 14px 14px 6px 14px; }"
  ".startmenu-username { font-weight: bold; font-size: 110%%; }"
  ".startmenu-tabs { padding: 0 10px; }"
  "button.sm-tab-arrow { min-width: 24px; padding: 0 2px; min-height: 28px; margin: 4px 2px; border-radius: 999px;"
  "  background-image: none; background-color: @theme_bg_color; border: 1px solid alpha(@borders, 0.8); }"
  "button.sm-tab { border: none; box-shadow: none; text-shadow: none; outline: none;"
  "  background-image: none; background-color: alpha(@theme_fg_color, 0.06);"
  "  border-radius: 999px; min-height: 28px; padding: 0 14px; margin: 4px 1px; }"
  "button.sm-tab:hover { background-color: alpha(@theme_fg_color, 0.13); }"
  "button.sm-tab.sm-active { background-color: @theme_selected_bg_color; font-weight: bold; }"
  "button.sm-tab.sm-active, button.sm-tab.sm-active label { color: @theme_selected_fg_color; }"
  ".sm-applist { background: transparent; }"
  ".sm-applist row { border-radius: 8px; padding: 6px 10px; margin: 1px 8px;"
  "  transition: background-color 120ms ease; }"
  ".sm-applist row:hover { background-color: alpha(@theme_fg_color, 0.08); }"
  ".sm-applist row:active { background-color: alpha(@theme_fg_color, 0.16); }"
  ".sm-applist row:selected { background-color: alpha(@theme_selected_bg_color, 0.92);"
  "  color: @theme_selected_fg_color; }"
  ".sm-applist row:selected:hover { background-color: @theme_selected_bg_color;"
  "  color: @theme_selected_fg_color; }"
  ".sm-grid { background: transparent; padding: 4px 10px 8px 10px; }"
  ".sm-grid flowboxchild { border-radius: 8px; padding: 8px 4px; margin: 2px;"
  "  transition: background-color 120ms ease; }"
  ".sm-grid flowboxchild:hover { background-color: alpha(@theme_fg_color, 0.08); }"
  ".sm-grid flowboxchild:active { background-color: alpha(@theme_fg_color, 0.16); }"
  ".sm-grid flowboxchild:selected { background-color: alpha(@theme_selected_bg_color, 0.92);"
  "  color: @theme_selected_fg_color; }"
  ".sm-grid flowboxchild:selected:hover { background-color: @theme_selected_bg_color;"
  "  color: @theme_selected_fg_color; }"
  ".sm-grid-name { font-size: 90%%; }"
  ".sm-section { font-weight: bold; font-size: 90%%; opacity: 0.6; padding: 10px 18px 4px 18px; }"
  ".sm-desc { font-size: 85%%; opacity: 0.65; }"
  ".sm-empty { opacity: 0.6; padding: 32px; }"
  ".startmenu-footer { padding: 10px 14px; border-top: 1px solid alpha(@borders, 0.8); }"
  ".startmenu-header entry { border-radius: 18px; min-height: 32px; }"
  "button.sm-session { border-radius: 9999px; min-width: 36px; min-height: 36px; padding: 0; }";

static void rebuild_list (StartMenu *m);
static void rebuild_tabs (StartMenu *m);

/* ---------- helpers ---------- */

static gint
query_style_radius (GdkScreen *screen, GType widget_type,
                    const gchar *object_name, const gchar *class_name)
{
  GtkWidgetPath *path = gtk_widget_path_new ();
  GtkStyleContext *context = gtk_style_context_new ();
  gint radius = 0;

  gtk_widget_path_append_type (path, widget_type);
  gtk_widget_path_iter_set_object_name (path, -1, object_name);
  if (class_name != NULL)
    gtk_widget_path_iter_add_class (path, -1, class_name);
  gtk_style_context_set_screen (context, screen);
  gtk_style_context_set_path (context, path);
  gtk_style_context_get (context, GTK_STATE_FLAG_NORMAL,
                         "border-radius", &radius, NULL);

  g_object_unref (context);
  gtk_widget_path_free (path);
  return radius;
}

static gint
detect_theme_corner_radius (GdkScreen *screen)
{
  gint radius;

  if (screen == NULL)
    return 8;

  radius = query_style_radius (screen, GTK_TYPE_POPOVER, "popover", "background");
  if (radius <= 0)
    radius = query_style_radius (screen, GTK_TYPE_MENU, "menu", "popup");
  if (radius <= 0)
    radius = query_style_radius (screen, GTK_TYPE_WINDOW, "decoration", NULL);

  return CLAMP (radius > 0 ? radius : 8, 0, 24);
}

static void
show_error (const gchar *title, const gchar *detail)
{
  GtkWidget *d = gtk_message_dialog_new (NULL, 0, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", title);
  if (detail != NULL)
    gtk_message_dialog_format_secondary_text (GTK_MESSAGE_DIALOG (d), "%s", detail);
  g_signal_connect (d, "response", G_CALLBACK (gtk_widget_destroy), NULL);
  gtk_window_present (GTK_WINDOW (d));
}

static void
ensure_model (StartMenu *m)
{
  if (m->model == NULL)
    {
      m->model = app_model_load ();
      rebuild_tabs (m);
    }
}

static const gchar *
view_kind_to_string (ViewKind v)
{
  switch (v)
    {
    case VIEW_RECENT:    return "recent";
    case VIEW_ALL:       return "all";
    case VIEW_CATEGORY:  return "category";
    case VIEW_FAVORITES:
    default:             return "favorites";
    }
}

static ViewKind
view_kind_from_string (const gchar *s)
{
  if (g_strcmp0 (s, "recent") == 0)
    return VIEW_RECENT;
  if (g_strcmp0 (s, "all") == 0)
    return VIEW_ALL;
  if (g_strcmp0 (s, "category") == 0)
    return VIEW_CATEGORY;
  return VIEW_FAVORITES;
}

static gboolean
model_has_category (AppModel *model, const gchar *cat)
{
  if (model == NULL || cat == NULL)
    return FALSE;
  for (guint i = 0; i < model->categories->len; i++)
    if (g_strcmp0 (g_ptr_array_index (model->categories, i), cat) == 0)
      return TRUE;
  return FALSE;
}

static void
apply_startup_tab (StartMenu *m)
{
  switch (m->settings.startup_tab)
    {
    case STARTUP_TAB_RECENT:
      m->view = VIEW_RECENT;
      g_clear_pointer (&m->category, g_free);
      break;
    case STARTUP_TAB_ALL:
      m->view = VIEW_ALL;
      g_clear_pointer (&m->category, g_free);
      break;
    case STARTUP_TAB_LAST:
      if (m->last_view == VIEW_CATEGORY)
        {
          if (model_has_category (m->model, m->last_category))
            {
              m->view = VIEW_CATEGORY;
              g_free (m->category);
              m->category = g_strdup (m->last_category);
            }
          else
            {
              m->view = VIEW_FAVORITES;
              g_clear_pointer (&m->category, g_free);
            }
        }
      else
        {
          m->view = m->last_view;
          g_clear_pointer (&m->category, g_free);
        }
      break;
    case STARTUP_TAB_FAVORITES:
    default:
      m->view = VIEW_FAVORITES;
      g_clear_pointer (&m->category, g_free);
      break;
    }
}

/* ---------- avatar ---------- */

static gchar *
find_avatar_path (void)
{
  gchar *c[3];
  gchar *found = NULL;

  c[0] = g_build_filename (g_get_home_dir (), ".face", NULL);
  c[1] = g_build_filename (g_get_home_dir (), ".face.icon", NULL);
  c[2] = g_build_filename ("/var/lib/AccountsService/icons", g_get_user_name (), NULL);
  for (gint i = 0; i < 3; i++)
    {
      if (found == NULL && g_file_test (c[i], G_FILE_TEST_IS_REGULAR))
        found = c[i];
      else
        g_free (c[i]);
    }
  return found;
}

static gboolean
load_avatar (StartMenu *m, GtkWidget *w)
{
  gint scale = gtk_widget_get_scale_factor (w), px = AVATAR_SIZE * scale;
  gchar *path = find_avatar_path ();
  GStatBuf st;
  gboolean has_stat = FALSE;
  GdkPixbuf *pb;

  if (path != NULL)
    {
      if (g_stat (path, &st) == 0)
        has_stat = TRUE;
      else
        g_clear_pointer (&path, g_free);
    }

  if (m->avatar_tried &&
      m->avatar_scale == scale &&
      g_strcmp0 (m->avatar_path, path) == 0 &&
      (!has_stat ||
       (m->avatar_mtime_sec == (gint64) st.st_mtim.tv_sec &&
        m->avatar_mtime_nsec == (gint64) st.st_mtim.tv_nsec &&
        m->avatar_size == (goffset) st.st_size &&
        m->avatar_ino == (guint64) st.st_ino)))
    {
      g_free (path);
      return FALSE;
    }

  g_clear_pointer (&m->avatar_surface, cairo_surface_destroy);
  g_free (m->avatar_path);
  m->avatar_path = path;
  m->avatar_tried = TRUE;
  m->avatar_scale = scale;
  m->avatar_mtime_sec = has_stat ? (gint64) st.st_mtim.tv_sec : 0;
  m->avatar_mtime_nsec = has_stat ? (gint64) st.st_mtim.tv_nsec : 0;
  m->avatar_size = has_stat ? (goffset) st.st_size : 0;
  m->avatar_ino = has_stat ? (guint64) st.st_ino : 0;

  if (m->avatar_path == NULL)
    return TRUE;
  pb = gdk_pixbuf_new_from_file (m->avatar_path, NULL);
  if (pb == NULL)
    return TRUE;
  {
    gint pw = gdk_pixbuf_get_width (pb), ph = gdk_pixbuf_get_height (pb), s = MIN (pw, ph);
    GdkPixbuf *sq = gdk_pixbuf_new_subpixbuf (pb, (pw - s) / 2, (ph - s) / 2, s, s);
    GdkPixbuf *sc = gdk_pixbuf_scale_simple (sq, px, px, GDK_INTERP_BILINEAR);
    if (sc != NULL)
      {
        m->avatar_surface = gdk_cairo_surface_create_from_pixbuf (sc, scale, NULL);
        g_object_unref (sc);
      }
    g_object_unref (sq);
  }
  g_object_unref (pb);
  return TRUE;
}

static gboolean
avatar_draw (GtkWidget *w, cairo_t *cr, gpointer data)
{
  StartMenu *m = data;
  gdouble r = AVATAR_SIZE / 2.0;

  if (!m->avatar_tried)
    load_avatar (m, w);

  cairo_arc (cr, r, r, r, 0, 2 * G_PI);
  cairo_clip (cr);
  if (m->avatar_surface != NULL)
    {
      cairo_set_source_surface (cr, m->avatar_surface, 0, 0);
      cairo_paint (cr);
    }
  else
    {
      /* Fallback avatar: accent circle with the user's initial. */
      cairo_text_extents_t ext;
      gchar initial[8] = "?";
      if (m->username != NULL && m->username[0] != '\0')
        {
          gchar *up = g_utf8_strup (m->username, g_utf8_next_char (m->username) - m->username);
          g_strlcpy (initial, up, sizeof initial);
          g_free (up);
        }
      cairo_set_source_rgb (cr, 0.20, 0.45, 0.80);
      cairo_paint (cr);
      cairo_set_source_rgb (cr, 1, 1, 1);
      cairo_select_font_face (cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
      cairo_set_font_size (cr, AVATAR_SIZE * 0.5);
      cairo_text_extents (cr, initial, &ext);
      cairo_move_to (cr, r - ext.width / 2 - ext.x_bearing, r - ext.height / 2 - ext.y_bearing);
      cairo_show_text (cr, initial);
    }
  return FALSE;
}

/* ---------- launching ---------- */

static void
launch_entry (StartMenu *m, AppEntry *e)
{
  GdkDisplay *display = gtk_widget_get_display (m->window);
  GdkAppLaunchContext *ctx = gdk_display_get_app_launch_context (display);
  GError *err = NULL;
  gboolean ok;

  gdk_app_launch_context_set_timestamp (ctx, gtk_get_current_event_time ());
  ok = g_app_info_launch (G_APP_INFO (e->info), NULL, G_APP_LAUNCH_CONTEXT (ctx), &err);
  g_object_unref (ctx);

  start_menu_popdown (m);
  if (ok)
    storage_add_recent (m->storage, e->id);
  else
    {
      show_error ("Could not launch application", err != NULL ? err->message : NULL);
      g_clear_error (&err);
    }
}

/* ---------- list population ---------- */

typedef struct { AppEntry *e; gint score; } Scored;

static gint
scored_cmp (gconstpointer a, gconstpointer b)
{
  const Scored *x = a, *y = b;
  if (x->score != y->score)
    return y->score - x->score;
  return g_utf8_collate (x->e->name_key, y->e->name_key);
}

static gint
entry_name_cmp (gconstpointer a, gconstpointer b)
{
  const AppEntry *x = *(const AppEntry * const *) a;
  const AppEntry *y = *(const AppEntry * const *) b;
  return g_utf8_collate (x->name_key, y->name_key);
}

static GPtrArray *
collect_entries (StartMenu *m, const gchar *query)
{
  GPtrArray *out = g_ptr_array_new ();

  if (m->model == NULL)
    return out;

  if (query != NULL && query[0] != '\0')
    {
      gchar *q = g_utf8_casefold (query, -1);
      GArray *scored = g_array_new (FALSE, FALSE, sizeof (Scored));
      for (guint i = 0; i < m->model->apps->len; i++)
        {
          Scored s = { g_ptr_array_index (m->model->apps, i), 0 };
          s.score = app_entry_match_score (s.e, q);
          if (s.score > 0)
            g_array_append_val (scored, s);
        }
      g_array_sort (scored, scored_cmp);
      for (guint i = 0; i < scored->len; i++)
        g_ptr_array_add (out, g_array_index (scored, Scored, i).e);
      g_array_free (scored, TRUE);
      g_free (q);
      return out;
    }

  switch (m->view)
    {
    case VIEW_FAVORITES:
    case VIEW_RECENT:
      {
        GPtrArray *ids = (m->view == VIEW_FAVORITES) ? storage_favorites (m->storage)
                                                     : storage_recent (m->storage);
        for (guint i = 0; i < ids->len; i++)
          {
            AppEntry *e = app_model_lookup (m->model, g_ptr_array_index (ids, i));
            if (e != NULL)               /* silently skip uninstalled apps */
              g_ptr_array_add (out, e);
          }
        break;
      }
    case VIEW_ALL:
    case VIEW_CATEGORY:
      for (guint i = 0; i < m->model->apps->len; i++)
        {
          AppEntry *e = g_ptr_array_index (m->model->apps, i);
          if (e->is_settings)
            continue;
          if (m->view == VIEW_CATEGORY && g_strcmp0 (e->category, m->category) != 0)
            continue;
          g_ptr_array_add (out, e);
        }
      if (m->view == VIEW_ALL && !m->settings.group_by_category)
        g_ptr_array_sort (out, entry_name_cmp);
      break;
    }
  return out;
}

static GtkWidget *
get_active_scrolled (StartMenu *m)
{
  return m->settings.display_mode == DISPLAY_MODE_GRID ? m->scrolled_grid : m->scrolled_list;
}

static gboolean
context_menu_cleanup_idle (gpointer data)
{
  StartMenu *m = data;

  if (m->context_menu != NULL)
    {
      gtk_widget_destroy (m->context_menu);
      m->context_menu = NULL;
    }
  if (!m->context_menu_open &&
      gtk_widget_get_visible (m->window) &&
      !gtk_window_is_active (GTK_WINDOW (m->window)))
    start_menu_popdown (m);

  return G_SOURCE_REMOVE;
}

static void
on_context_menu_deactivate (GtkMenuShell *shell, gpointer data)
{
  StartMenu *m = data;
  (void) shell;
  m->context_menu_open = FALSE;
  g_idle_add (context_menu_cleanup_idle, m);
}

static void
on_context_fav_activate (GtkMenuItem *item, gpointer data)
{
  StartMenu *m = data;
  AppEntry *e = g_object_get_data (G_OBJECT (item), "entry");
  gboolean now;

  if (e == NULL)
    return;

  now = !storage_is_favorite (m->storage, e->id);
  storage_set_favorite (m->storage, e->id, now);

  if (m->view == VIEW_FAVORITES && !m->searching)
    {
      GtkWidget *sw = get_active_scrolled (m);
      GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (sw));
      gdouble pos = gtk_adjustment_get_value (vadj);
      rebuild_list (m);
      gtk_adjustment_set_value (vadj, pos);
    }
}

static void
on_context_launch_activate (GtkMenuItem *item, gpointer data)
{
  StartMenu *m = data;
  AppEntry *e = g_object_get_data (G_OBJECT (item), "entry");
  if (e != NULL)
    launch_entry (m, e);
}

static void
show_app_context_menu (StartMenu *m, AppEntry *e, GdkEventButton *ev)
{
  GtkWidget *menu, *fav_item, *launch_item;
  gboolean is_fav;

  if (m->context_menu != NULL)
    {
      gtk_widget_destroy (m->context_menu);
      m->context_menu = NULL;
    }

  is_fav = storage_is_favorite (m->storage, e->id);
  menu = gtk_menu_new ();
  m->context_menu = menu;

  fav_item = gtk_menu_item_new_with_label (is_fav ? "Remove from Favorites" : "Add to Favorites");
  g_object_set_data (G_OBJECT (fav_item), "entry", e);
  g_signal_connect (fav_item, "activate", G_CALLBACK (on_context_fav_activate), m);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), fav_item);

  launch_item = gtk_menu_item_new_with_label ("Launch");
  g_object_set_data (G_OBJECT (launch_item), "entry", e);
  g_signal_connect (launch_item, "activate", G_CALLBACK (on_context_launch_activate), m);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), launch_item);

  g_signal_connect (menu, "deactivate", G_CALLBACK (on_context_menu_deactivate), m);
  gtk_widget_show_all (menu);

  m->context_menu_open = TRUE;
  gtk_menu_popup_at_pointer (GTK_MENU (menu), (GdkEvent *) ev);
}

static GtkWidget *
make_app_icon (AppEntry *e, gint pixel_size)
{
  GIcon *icon = g_app_info_get_icon (G_APP_INFO (e->info));
  GtkWidget *img = (icon != NULL)
                   ? gtk_image_new_from_gicon (icon, GTK_ICON_SIZE_DND)
                   : gtk_image_new_from_icon_name ("application-x-executable", GTK_ICON_SIZE_DND);
  gtk_image_set_pixel_size (GTK_IMAGE (img), pixel_size);
  return img;
}

static GtkWidget *
row_new (StartMenu *m, AppEntry *e)
{
  GtkWidget *row = gtk_list_box_row_new ();
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget *img, *vbox, *name;

  g_object_set_data (G_OBJECT (row), "entry", e);

  img = make_app_icon (e, m->settings.icon_size);
  gtk_widget_set_valign (img, GTK_ALIGN_CENTER);

  vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_valign (vbox, GTK_ALIGN_CENTER);
  name = gtk_label_new (e->name);
  gtk_label_set_xalign (GTK_LABEL (name), 0);
  gtk_label_set_ellipsize (GTK_LABEL (name), PANGO_ELLIPSIZE_END);
  gtk_box_pack_start (GTK_BOX (vbox), name, FALSE, FALSE, 0);
  if (e->description != NULL && e->description[0] != '\0')
    {
      GtkWidget *desc = gtk_label_new (e->description);
      gtk_label_set_xalign (GTK_LABEL (desc), 0);
      gtk_label_set_ellipsize (GTK_LABEL (desc), PANGO_ELLIPSIZE_END);
      gtk_style_context_add_class (gtk_widget_get_style_context (desc), "sm-desc");
      gtk_box_pack_start (GTK_BOX (vbox), desc, FALSE, FALSE, 0);
    }

  gtk_widget_set_size_request (box, -1, MAX (m->settings.icon_size, 32) + 8);
  gtk_box_pack_start (GTK_BOX (box), img, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (box), vbox, TRUE, TRUE, 0);
  gtk_container_add (GTK_CONTAINER (row), box);
  gtk_widget_show_all (row);
  return row;
}

static GtkWidget *
tile_new (StartMenu *m, AppEntry *e)
{
  GtkWidget *child = gtk_flow_box_child_new ();
  GtkWidget *vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  GtkWidget *img, *name;

  g_object_set_data (G_OBJECT (child), "entry", e);
  gtk_widget_set_hexpand (child, TRUE);
  gtk_widget_set_halign (vbox, GTK_ALIGN_FILL);
  gtk_widget_set_valign (vbox, GTK_ALIGN_START);

  img = make_app_icon (e, m->settings.icon_size);
  gtk_widget_set_halign (img, GTK_ALIGN_CENTER);
  gtk_widget_set_margin_top (img, 4);

  name = gtk_label_new (e->name);
  gtk_label_set_xalign (GTK_LABEL (name), 0.5f);
  gtk_label_set_justify (GTK_LABEL (name), GTK_JUSTIFY_CENTER);
  gtk_label_set_ellipsize (GTK_LABEL (name), PANGO_ELLIPSIZE_END);
  gtk_label_set_lines (GTK_LABEL (name), 2);
  gtk_label_set_line_wrap (GTK_LABEL (name), TRUE);
  gtk_label_set_line_wrap_mode (GTK_LABEL (name), PANGO_WRAP_WORD_CHAR);
  gtk_widget_set_size_request (name, -1, 34);
  gtk_style_context_add_class (gtk_widget_get_style_context (name), "sm-grid-name");

  gtk_box_pack_start (GTK_BOX (vbox), img, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (vbox), name, FALSE, FALSE, 0);

  gtk_container_add (GTK_CONTAINER (child), vbox);
  gtk_widget_set_tooltip_text (child, (e->description != NULL && e->description[0] != '\0')
                                      ? e->description : e->name);
  gtk_widget_show_all (child);
  return child;
}

static void
on_grid_child_activated (GtkFlowBox *box, GtkFlowBoxChild *child, gpointer data)
{
  (void) box;
  launch_entry (data, g_object_get_data (G_OBJECT (child), "entry"));
}

static gboolean
on_grid_button_press (GtkWidget *widget, GdkEventButton *ev, gpointer data)
{
  StartMenu *m = data;

  if (ev->type == GDK_BUTTON_PRESS && ev->button == GDK_BUTTON_SECONDARY)
    {
      GtkFlowBoxChild *child = gtk_flow_box_get_child_at_pos (GTK_FLOW_BOX (widget),
                                                              (gint) ev->x, (gint) ev->y);
      if (child != NULL)
        {
          AppEntry *e = g_object_get_data (G_OBJECT (child), "entry");
          if (e != NULL)
            {
              gtk_flow_box_select_child (GTK_FLOW_BOX (widget), child);
              show_app_context_menu (m, e, ev);
              return TRUE;
            }
        }
    }
  return FALSE;
}

static void
set_hovered_grid_child (StartMenu *m, GtkWidget *child)
{
  if (m->hovered_grid_child == child)
    return;
  if (m->hovered_grid_child != NULL)
    gtk_widget_unset_state_flags (m->hovered_grid_child, GTK_STATE_FLAG_PRELIGHT);
  m->hovered_grid_child = child;
  if (m->hovered_grid_child != NULL)
    gtk_widget_set_state_flags (m->hovered_grid_child, GTK_STATE_FLAG_PRELIGHT, FALSE);
}

static gboolean
on_grid_motion_notify (GtkWidget *widget, GdkEventMotion *ev, gpointer data)
{
  StartMenu *m = data;
  GtkFlowBoxChild *child = gtk_flow_box_get_child_at_pos (GTK_FLOW_BOX (widget),
                                                          (gint) ev->x, (gint) ev->y);
  set_hovered_grid_child (m, child != NULL ? GTK_WIDGET (child) : NULL);
  return FALSE;
}

static gboolean
on_grid_leave_notify (GtkWidget *widget, GdkEventCrossing *ev, gpointer data)
{
  StartMenu *m = data;
  (void) widget;
  if (ev->detail != GDK_NOTIFY_INFERIOR)
    set_hovered_grid_child (m, NULL);
  return FALSE;
}

static GtkWidget *
create_flowbox (StartMenu *m)
{
  GtkWidget *fb = gtk_flow_box_new ();
  guint cols = (guint) CLAMP (m->settings.grid_columns, SM_MIN_GRID_COLUMNS, SM_MAX_GRID_COLUMNS);

  gtk_flow_box_set_selection_mode (GTK_FLOW_BOX (fb), GTK_SELECTION_SINGLE);
  gtk_flow_box_set_activate_on_single_click (GTK_FLOW_BOX (fb), TRUE);
  gtk_flow_box_set_homogeneous (GTK_FLOW_BOX (fb), TRUE);
  gtk_flow_box_set_column_spacing (GTK_FLOW_BOX (fb), 4);
  gtk_flow_box_set_row_spacing (GTK_FLOW_BOX (fb), 4);
  gtk_flow_box_set_min_children_per_line (GTK_FLOW_BOX (fb), cols);
  gtk_flow_box_set_max_children_per_line (GTK_FLOW_BOX (fb), cols);
  gtk_style_context_add_class (gtk_widget_get_style_context (fb), "sm-grid");
  gtk_widget_add_events (fb, GDK_POINTER_MOTION_MASK | GDK_LEAVE_NOTIFY_MASK);
  g_signal_connect (fb, "child-activated", G_CALLBACK (on_grid_child_activated), m);
  g_signal_connect (fb, "button-press-event", G_CALLBACK (on_grid_button_press), m);
  g_signal_connect (fb, "motion-notify-event", G_CALLBACK (on_grid_motion_notify), m);
  g_signal_connect (fb, "leave-notify-event", G_CALLBACK (on_grid_leave_notify), m);
  return fb;
}

static gboolean
should_group_by_category (StartMenu *m)
{
  return m->view == VIEW_ALL && !m->searching && m->settings.group_by_category;
}

static void
header_func (GtkListBoxRow *row, GtkListBoxRow *before, gpointer data)
{
  StartMenu *m = data;
  AppEntry *e = g_object_get_data (G_OBJECT (row), "entry");
  AppEntry *p = before != NULL ? g_object_get_data (G_OBJECT (before), "entry") : NULL;

  if (should_group_by_category (m) && e != NULL &&
      (p == NULL || g_strcmp0 (p->category, e->category) != 0))
    {
      GtkWidget *label = gtk_label_new (e->category);
      gtk_label_set_xalign (GTK_LABEL (label), 0);
      gtk_style_context_add_class (gtk_widget_get_style_context (label), "sm-section");
      gtk_widget_show (label);
      gtk_list_box_row_set_header (row, label);
    }
  else
    gtk_list_box_row_set_header (row, NULL);
}

static void
render_grid_items (StartMenu *m, GPtrArray *items, const gchar *empty)
{
  GList *children = gtk_container_get_children (GTK_CONTAINER (m->grid_content));
  m->hovered_grid_child = NULL;
  for (GList *l = children; l != NULL; l = l->next)
    gtk_widget_destroy (GTK_WIDGET (l->data));
  g_list_free (children);
  m->first_grid_flowbox = NULL;

  if (items->len == 0)
    {
      gtk_label_set_text (GTK_LABEL (m->placeholder_grid), empty);
      gtk_widget_show (m->placeholder_grid);
      gtk_widget_hide (m->grid_content);
      return;
    }

  gtk_widget_hide (m->placeholder_grid);
  gtk_widget_show (m->grid_content);

  if (should_group_by_category (m))
    {
      const gchar *cur_cat = NULL;
      GtkWidget *cur_fb = NULL;

      for (guint i = 0; i < items->len; i++)
        {
          AppEntry *e = g_ptr_array_index (items, i);
          if (cur_fb == NULL || g_strcmp0 (cur_cat, e->category) != 0)
            {
              GtkWidget *label = gtk_label_new (e->category);
              gtk_label_set_xalign (GTK_LABEL (label), 0);
              gtk_style_context_add_class (gtk_widget_get_style_context (label), "sm-section");
              gtk_widget_show (label);
              gtk_box_pack_start (GTK_BOX (m->grid_content), label, FALSE, FALSE, 0);

              cur_fb = create_flowbox (m);
              if (m->first_grid_flowbox == NULL)
                m->first_grid_flowbox = cur_fb;
              gtk_widget_show (cur_fb);
              gtk_box_pack_start (GTK_BOX (m->grid_content), cur_fb, FALSE, FALSE, 0);
              cur_cat = e->category;
            }
          gtk_flow_box_insert (GTK_FLOW_BOX (cur_fb), tile_new (m, e), -1);
        }
    }
  else
    {
      GtkWidget *fb = create_flowbox (m);
      m->first_grid_flowbox = fb;
      for (guint i = 0; i < items->len; i++)
        gtk_flow_box_insert (GTK_FLOW_BOX (fb), tile_new (m, g_ptr_array_index (items, i)), -1);
      gtk_widget_show (fb);
      gtk_box_pack_start (GTK_BOX (m->grid_content), fb, FALSE, FALSE, 0);

      if (m->searching)
        {
          GtkFlowBoxChild *first = gtk_flow_box_get_child_at_index (GTK_FLOW_BOX (fb), 0);
          if (first != NULL)
            gtk_flow_box_select_child (GTK_FLOW_BOX (fb), first);
        }
    }
}

static void
render_list_items (StartMenu *m, GPtrArray *items, const gchar *empty)
{
  GList *children = gtk_container_get_children (GTK_CONTAINER (m->list));
  for (GList *l = children; l != NULL; l = l->next)
    gtk_widget_destroy (GTK_WIDGET (l->data));
  g_list_free (children);

  for (guint i = 0; i < items->len; i++)
    gtk_list_box_insert (GTK_LIST_BOX (m->list), row_new (m, g_ptr_array_index (items, i)), -1);
  gtk_list_box_invalidate_headers (GTK_LIST_BOX (m->list));
  gtk_label_set_text (GTK_LABEL (m->placeholder_list), empty);

  if (m->searching)
    {
      GtkListBoxRow *first = gtk_list_box_get_row_at_index (GTK_LIST_BOX (m->list), 0);
      if (first != NULL)
        gtk_list_box_select_row (GTK_LIST_BOX (m->list), first);
    }
}

static void
rebuild_list (StartMenu *m)
{
  const gchar *query = gtk_entry_get_text (GTK_ENTRY (m->entry));
  GPtrArray *items;
  const gchar *empty;
  gboolean is_grid = (m->settings.display_mode == DISPLAY_MODE_GRID);

  m->searching = (query[0] != '\0');
  if (m->searching)
    empty = "No matching applications";
  else if (m->view == VIEW_FAVORITES)
    empty = "No favorites yet.\nRight-click an app to add it to Favorites.";
  else if (m->view == VIEW_RECENT)
    empty = "No recent applications";
  else
    empty = "No applications found";

  items = collect_entries (m, query);

  if (is_grid)
    {
      gtk_stack_set_visible_child_name (GTK_STACK (m->view_stack), "grid");
      render_grid_items (m, items, empty);
      gtk_adjustment_set_value (
        gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (m->scrolled_grid)), 0);
    }
  else
    {
      gtk_stack_set_visible_child_name (GTK_STACK (m->view_stack), "list");
      render_list_items (m, items, empty);
      gtk_adjustment_set_value (
        gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (m->scrolled_list)), 0);
    }

  g_ptr_array_unref (items);
}

/* ---------- tabs ---------- */

static gboolean
tab_scroll_tick (GtkWidget *widget, GdkFrameClock *clock, gpointer data)
{
  StartMenu *m = data;
  GtkAdjustment *h = gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (m->tab_scroll));
  gdouble cur = gtk_adjustment_get_value (h);
  gdouble diff = m->tab_scroll_target - cur;

  (void) widget;
  (void) clock;

  if (fabs (diff) < 0.75)
    {
      gtk_adjustment_set_value (h, m->tab_scroll_target);
      m->tab_scroll_tick_id = 0;
      return G_SOURCE_REMOVE;
    }

  gtk_adjustment_set_value (h, cur + diff * 0.35);
  return G_SOURCE_CONTINUE;
}

static void
scroll_tabs_to (StartMenu *m, gdouble target, gboolean animate)
{
  GtkAdjustment *h = gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (m->tab_scroll));
  gdouble lower = gtk_adjustment_get_lower (h);
  gdouble upper = gtk_adjustment_get_upper (h);
  gdouble page = gtk_adjustment_get_page_size (h);
  gdouble max_val = MAX (lower, upper - page);

  m->tab_scroll_target = CLAMP (target, lower, max_val);

  if (!animate || !gtk_widget_get_mapped (m->tab_scroll))
    {
      if (m->tab_scroll_tick_id != 0)
        {
          gtk_widget_remove_tick_callback (m->tab_scroll, m->tab_scroll_tick_id);
          m->tab_scroll_tick_id = 0;
        }
      gtk_adjustment_set_value (h, m->tab_scroll_target);
      return;
    }

  if (m->tab_scroll_tick_id == 0)
    m->tab_scroll_tick_id = gtk_widget_add_tick_callback (m->tab_scroll, tab_scroll_tick, m, NULL);
}

static gboolean
on_tab_scroll_event (GtkWidget *widget, GdkEventScroll *ev, gpointer data)
{
  StartMenu *m = data;
  GtkAdjustment *h = gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (m->tab_scroll));
  gdouble base = (m->tab_scroll_tick_id != 0) ? m->tab_scroll_target : gtk_adjustment_get_value (h);
  gdouble delta = 0.0;
  gdouble step = MAX (120.0, gtk_adjustment_get_page_size (h) * 0.4);

  (void) widget;

  if (ev->direction == GDK_SCROLL_SMOOTH)
    {
      gdouble dx = 0.0, dy = 0.0;
      if (gdk_event_get_scroll_deltas ((GdkEvent *) ev, &dx, &dy))
        delta = (fabs (dx) > fabs (dy) ? dx : dy) * step;
    }
  else if (ev->direction == GDK_SCROLL_UP || ev->direction == GDK_SCROLL_LEFT)
    delta = -step;
  else if (ev->direction == GDK_SCROLL_DOWN || ev->direction == GDK_SCROLL_RIGHT)
    delta = step;

  if (delta != 0.0)
    {
      m->tab_follow_active = FALSE;
      scroll_tabs_to (m, base + delta, TRUE);
    }

  /* Always consume scroll events over the category bar so they never scroll the app list. */
  return TRUE;
}

static void
on_tab_arrow_clicked (GtkButton *b, gpointer data)
{
  StartMenu *m = data;
  GtkAdjustment *h = gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (m->tab_scroll));
  gdouble base = (m->tab_scroll_tick_id != 0) ? m->tab_scroll_target : gtk_adjustment_get_value (h);
  gdouble step = gtk_adjustment_get_page_size (h) * 0.7;

  m->tab_follow_active = FALSE;
  scroll_tabs_to (m, base + (GTK_WIDGET (b) == m->tab_prev ? -step : step), TRUE);
}

static void
update_tab_arrows (GtkAdjustment *h, gpointer data)
{
  StartMenu *m = data;
  gdouble value = gtk_adjustment_get_value (h);
  gdouble max_val = gtk_adjustment_get_upper (h) - gtk_adjustment_get_page_size (h);

  /* Shown only while hovered, and only on a side that can still scroll. */
  gtk_widget_set_visible (m->tab_prev, m->tab_hovered && value > gtk_adjustment_get_lower (h) + 0.5);
  gtk_widget_set_visible (m->tab_next, m->tab_hovered && value < max_val - 0.5);
}

static void
set_tab_hovered (StartMenu *m, gboolean hovered)
{
  m->tab_hovered = hovered;
  update_tab_arrows (gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (m->tab_scroll)), m);
}

static gboolean
on_tab_bar_crossing (GtkWidget *w, GdkEventCrossing *ev, gpointer data)
{
  (void) w;
  /* Moving between the bar and its own children is not leaving it. */
  if (ev->detail != GDK_NOTIFY_INFERIOR)
    set_tab_hovered (data, ev->type == GDK_ENTER_NOTIFY);
  return FALSE;
}

static void
on_tab_bar_unmap (GtkWidget *w, gpointer data)
{
  (void) w;
  set_tab_hovered (data, FALSE);
}

static void
on_tab_drag_begin (GtkGestureDrag *g, gdouble x, gdouble y, gpointer data)
{
  StartMenu *m = data;
  GtkAdjustment *h = gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (m->tab_scroll));

  (void) g;
  (void) x;
  (void) y;
  scroll_tabs_to (m, gtk_adjustment_get_value (h), FALSE);   /* stop any animation */
  m->tab_drag_start = gtk_adjustment_get_value (h);
  m->tab_dragging = FALSE;
}

static void
on_tab_drag_update (GtkGestureDrag *g, gdouble dx, gdouble dy, gpointer data)
{
  StartMenu *m = data;

  (void) dy;
  if (!m->tab_dragging)
    {
      if (!gtk_drag_check_threshold (m->tab_scroll, 0, 0, (gint) dx, 0))
        return;
      m->tab_dragging = TRUE;
      m->tab_follow_active = FALSE;
      /* Claiming cancels the tab button's click, so a drag never switches tabs. */
      gtk_gesture_set_state (GTK_GESTURE (g), GTK_EVENT_SEQUENCE_CLAIMED);
    }
  scroll_tabs_to (m, m->tab_drag_start - dx, FALSE);
}

static void
ensure_active_tab_visible (StartMenu *m, gboolean animate)
{
  if (m->searching)
    return;

  for (guint i = 0; i < m->tabs->len; i++)
    {
      GtkWidget *b = g_ptr_array_index (m->tabs, i);
      if (gtk_style_context_has_class (gtk_widget_get_style_context (b), "sm-active"))
        {
          GtkAllocation a;
          gtk_widget_get_allocation (b, &a);
          if (a.width > 1)
            {
              GtkAdjustment *h = gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (m->tab_scroll));
              gdouble cur = gtk_adjustment_get_value (h);
              gdouble page = gtk_adjustment_get_page_size (h);
              gdouble left = (gdouble) a.x - 32.0;
              gdouble right = (gdouble) (a.x + a.width) + 32.0;

              if (page > 0)
                {
                  if (left < cur)
                    scroll_tabs_to (m, left, animate);
                  else if (right > cur + page)
                    scroll_tabs_to (m, right - page, animate);
                }
            }
          break;
        }
    }
}

static void
on_tab_box_size_allocate (GtkWidget *w, GtkAllocation *alloc, gpointer data)
{
  (void) w;
  (void) alloc;
  StartMenu *m = data;

  if (m->tab_follow_active)
    ensure_active_tab_visible (m, FALSE);
}

static void
update_tab_styles (StartMenu *m)
{
  for (guint i = 0; i < m->tabs->len; i++)
    {
      GtkWidget *b = g_ptr_array_index (m->tabs, i);
      ViewKind kind = (ViewKind) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (b), "kind"));
      const gchar *cat = g_object_get_data (G_OBJECT (b), "category");
      gboolean active = !m->searching && kind == m->view &&
                        (kind != VIEW_CATEGORY || g_strcmp0 (cat, m->category) == 0);
      GtkStyleContext *ctx = gtk_widget_get_style_context (b);

      if (active)
        gtk_style_context_add_class (ctx, "sm-active");
      else
        gtk_style_context_remove_class (ctx, "sm-active");
    }
  m->tab_follow_active = TRUE;
  ensure_active_tab_visible (m, TRUE);
}

static void
on_tab_clicked (GtkButton *b, gpointer data)
{
  StartMenu *m = data;

  m->view = (ViewKind) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (b), "kind"));
  g_free (m->category);
  m->category = g_strdup (g_object_get_data (G_OBJECT (b), "category"));

  m->last_view = m->view;
  g_free (m->last_category);
  m->last_category = g_strdup (m->category);
  settings_save_last_tab (m->plugin, view_kind_to_string (m->last_view), m->last_category);

  if (gtk_entry_get_text (GTK_ENTRY (m->entry))[0] != '\0')
    gtk_entry_set_text (GTK_ENTRY (m->entry), "");    /* triggers search-changed -> rebuild */
  rebuild_list (m);
  update_tab_styles (m);
}

static void
add_tab (StartMenu *m, const gchar *label, ViewKind kind, const gchar *category)
{
  GtkWidget *b = gtk_button_new_with_label (label);

  gtk_button_set_relief (GTK_BUTTON (b), GTK_RELIEF_NONE);
  gtk_widget_set_can_focus (b, FALSE);
  gtk_widget_add_events (b, GDK_BUTTON1_MOTION_MASK);   /* for drag-to-scroll */
  gtk_style_context_add_class (gtk_widget_get_style_context (b), "sm-tab");
  g_object_set_data (G_OBJECT (b), "kind", GINT_TO_POINTER (kind));
  g_object_set_data_full (G_OBJECT (b), "category", g_strdup (category), g_free);
  g_signal_connect (b, "clicked", G_CALLBACK (on_tab_clicked), m);
  gtk_box_pack_start (GTK_BOX (m->tab_box), b, FALSE, FALSE, 0);
  gtk_widget_show (b);
  g_ptr_array_add (m->tabs, b);
}

static void
rebuild_tabs (StartMenu *m)
{
  GList *children = gtk_container_get_children (GTK_CONTAINER (m->tab_box));
  GtkWidget *sep;
  gboolean category_still_exists = FALSE;

  for (GList *l = children; l != NULL; l = l->next)
    gtk_widget_destroy (GTK_WIDGET (l->data));
  g_list_free (children);
  g_ptr_array_set_size (m->tabs, 0);

  add_tab (m, "Favorites", VIEW_FAVORITES, NULL);
  add_tab (m, "Recent", VIEW_RECENT, NULL);
  add_tab (m, "All Applications", VIEW_ALL, NULL);
  sep = gtk_separator_new (GTK_ORIENTATION_VERTICAL);
  gtk_widget_set_margin_top (sep, 8);
  gtk_widget_set_margin_bottom (sep, 8);
  gtk_widget_set_margin_start (sep, 4);
  gtk_widget_set_margin_end (sep, 4);
  gtk_box_pack_start (GTK_BOX (m->tab_box), sep, FALSE, FALSE, 0);
  gtk_widget_show (sep);

  if (m->model != NULL)
    for (guint i = 0; i < m->model->categories->len; i++)
      {
        const gchar *c = g_ptr_array_index (m->model->categories, i);
        add_tab (m, c, VIEW_CATEGORY, c);
        if (g_strcmp0 (c, m->category) == 0)
          category_still_exists = TRUE;
      }
  if (m->view == VIEW_CATEGORY && !category_still_exists)
    m->view = VIEW_ALL;
  update_tab_styles (m);
}

/* ---------- search & keyboard ---------- */

static void
on_search_changed (GtkSearchEntry *e, gpointer data)
{
  StartMenu *m = data;
  (void) e;
  rebuild_list (m);
  update_tab_styles (m);
}

static void
on_search_activate (GtkEntry *e, gpointer data)
{
  StartMenu *m = data;
  (void) e;

  if (m->settings.display_mode == DISPLAY_MODE_GRID)
    {
      if (m->first_grid_flowbox != NULL)
        {
          GList *sel = gtk_flow_box_get_selected_children (GTK_FLOW_BOX (m->first_grid_flowbox));
          GtkFlowBoxChild *child = (sel != NULL)
                                   ? GTK_FLOW_BOX_CHILD (sel->data)
                                   : gtk_flow_box_get_child_at_index (GTK_FLOW_BOX (m->first_grid_flowbox), 0);
          g_list_free (sel);
          if (child != NULL)
            launch_entry (m, g_object_get_data (G_OBJECT (child), "entry"));
        }
    }
  else
    {
      GtkListBoxRow *row = gtk_list_box_get_selected_row (GTK_LIST_BOX (m->list));
      if (row == NULL)
        row = gtk_list_box_get_row_at_index (GTK_LIST_BOX (m->list), 0);
      if (row != NULL)
        launch_entry (m, g_object_get_data (G_OBJECT (row), "entry"));
    }
}

static gboolean
on_list_button_press (GtkWidget *widget, GdkEventButton *ev, gpointer data)
{
  StartMenu *m = data;

  if (ev->type == GDK_BUTTON_PRESS && ev->button == GDK_BUTTON_SECONDARY)
    {
      GtkListBoxRow *row = gtk_list_box_get_row_at_y (GTK_LIST_BOX (widget), (gint) ev->y);
      if (row != NULL)
        {
          AppEntry *e = g_object_get_data (G_OBJECT (row), "entry");
          if (e != NULL)
            {
              gtk_list_box_select_row (GTK_LIST_BOX (widget), row);
              show_app_context_menu (m, e, ev);
              return TRUE;
            }
        }
    }
  return FALSE;
}

static void
on_row_activated (GtkListBox *box, GtkListBoxRow *row, gpointer data)
{
  (void) box;
  launch_entry (data, g_object_get_data (G_OBJECT (row), "entry"));
}

static gboolean
on_key_press (GtkWidget *w, GdkEventKey *ev, gpointer data)
{
  StartMenu *m = data;
  GtkWidget *focus = gtk_window_get_focus (GTK_WINDOW (w));

  if (ev->keyval == GDK_KEY_Escape)
    {
      start_menu_popdown (m);
      return TRUE;
    }

  if (m->settings.display_mode == DISPLAY_MODE_GRID)
    {
      GtkFlowBoxChild *first = (m->first_grid_flowbox != NULL)
                               ? gtk_flow_box_get_child_at_index (GTK_FLOW_BOX (m->first_grid_flowbox), 0)
                               : NULL;
      if (ev->keyval == GDK_KEY_Down && focus == m->entry && first != NULL)
        {
          gtk_flow_box_select_child (GTK_FLOW_BOX (m->first_grid_flowbox), first);
          gtk_widget_grab_focus (GTK_WIDGET (first));
          return TRUE;
        }
      if (ev->keyval == GDK_KEY_Up && first != NULL && focus == GTK_WIDGET (first))
        {
          gtk_widget_grab_focus (m->entry);
          return TRUE;
        }
    }
  else
    {
      GtkListBoxRow *first = gtk_list_box_get_row_at_index (GTK_LIST_BOX (m->list), 0);
      if (ev->keyval == GDK_KEY_Down && focus == m->entry && first != NULL)
        {
          gtk_list_box_select_row (GTK_LIST_BOX (m->list), first);
          gtk_widget_grab_focus (GTK_WIDGET (first));
          return TRUE;
        }
      if (ev->keyval == GDK_KEY_Up && first != NULL && focus == GTK_WIDGET (first))
        {
          gtk_widget_grab_focus (m->entry);
          return TRUE;
        }
    }

  /* Typing anywhere redirects to the search field. */
  if (focus != m->entry && (ev->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) == 0)
    {
      gunichar uc = gdk_keyval_to_unicode (ev->keyval);
      if (uc != 0 && g_unichar_isprint (uc))
        {
          gtk_widget_grab_focus (m->entry);
          gtk_editable_set_position (GTK_EDITABLE (m->entry), -1);   /* drop select-all */
          gtk_widget_event (m->entry, (GdkEvent *) ev);
          return TRUE;
        }
    }
  return FALSE;
}

/* ---------- session buttons ---------- */

static void
on_session_response (GtkDialog *d, gint resp, gpointer data)
{
  gboolean shutdown = GPOINTER_TO_INT (data);
  GError *err = NULL;

  gtk_widget_destroy (GTK_WIDGET (d));
  if (resp != GTK_RESPONSE_ACCEPT)
    return;
  if (!(shutdown ? session_shutdown (&err) : session_logout (&err)))
    {
      show_error (shutdown ? "Could not shut down" : "Could not log out", err != NULL ? err->message : NULL);
      g_clear_error (&err);
    }
}

static void
confirm_session_action (StartMenu *m, gboolean shutdown)
{
  GtkWidget *d;

  start_menu_popdown (m);
  d = gtk_message_dialog_new (NULL, 0, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s",
                              shutdown ? "Shut down this computer?" : "Log out of this session?");
  gtk_message_dialog_format_secondary_text (GTK_MESSAGE_DIALOG (d), "%s",
    "Applications will be asked to close. Unsaved work may be lost.");
  gtk_dialog_add_buttons (GTK_DIALOG (d), "_Cancel", GTK_RESPONSE_CANCEL,
                          shutdown ? "_Shut Down" : "_Log Out", GTK_RESPONSE_ACCEPT, NULL);
  gtk_dialog_set_default_response (GTK_DIALOG (d), GTK_RESPONSE_CANCEL);
  gtk_window_set_position (GTK_WINDOW (d), GTK_WIN_POS_CENTER);
  gtk_window_set_keep_above (GTK_WINDOW (d), TRUE);
  g_signal_connect (d, "response", G_CALLBACK (on_session_response), GINT_TO_POINTER (shutdown));
  gtk_window_present (GTK_WINDOW (d));
}

static void on_shutdown_clicked (GtkButton *b, gpointer m) { (void) b; confirm_session_action (m, TRUE); }
static void
on_power_menu_item (GtkMenuItem *item, gpointer data)
{
  StartMenu *m = data;
  guint action = GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (item), "sm-action"));
  GError *err = NULL;
  gboolean ok = FALSE;
  if (action == 2) {
    start_menu_popdown (m);
    if (!session_restart (&err)) { show_error ("Could not restart", err ? err->message : NULL); g_clear_error (&err); }
    return;
  }
  if (action == 3) { confirm_session_action (m, FALSE); return; }
  start_menu_popdown (m);
  ok = action == 1 ? session_sleep (&err) : session_switch_user (&err);
  if (!ok) { show_error (action == 1 ? "Could not suspend" : "Could not switch user", err ? err->message : NULL); g_clear_error (&err); }
}

static void
on_logout_clicked (GtkButton *button, gpointer data)
{
  StartMenu *m = data;
  GtkWidget *menu = gtk_menu_new ();
  const gchar *labels[] = { "Sleep", "Restart", "Log out", "Switch user" };
  for (guint i = 0; i < G_N_ELEMENTS (labels); i++) {
    GtkWidget *item = gtk_menu_item_new_with_label (labels[i]);
    gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
    g_object_set_data (G_OBJECT (item), "sm-action", GUINT_TO_POINTER (i + 1));
    g_signal_connect (item, "activate", G_CALLBACK (on_power_menu_item), m);
  }
  m->context_menu_open = TRUE;
  g_signal_connect (menu, "deactivate", G_CALLBACK (on_context_menu_deactivate), m);
  gtk_widget_show_all (menu);
  gtk_menu_popup_at_widget (GTK_MENU (menu), GTK_WIDGET (button), GDK_GRAVITY_SOUTH_WEST,
                            GDK_GRAVITY_NORTH_WEST, NULL);
}

/* Open Aurel Settings, or the Xfce Settings Manager if it cannot be started. */
static void
on_settings_clicked (GtkButton *b, gpointer data)
{
  StartMenu *m = data;
  GError *error = NULL;

  (void) b;
  start_menu_popdown (m);
  if (g_spawn_command_line_async ("aurel-settings", NULL))
    return;
  if (!g_spawn_command_line_async ("xfce4-settings-manager", &error))
    {
      g_warning ("Could not open any settings app: %s", error->message);
      g_error_free (error);
    }
}

/* Same lookup as Whisker Menu: the Xfce icon if the theme has it, else the generic one. */
static const gchar *
themed_icon (const gchar *icon, const gchar *fallback)
{
  return gtk_icon_theme_has_icon (gtk_icon_theme_get_default (), icon) ? icon : fallback;
}

static GtkWidget *
session_button (const gchar *icon, const gchar *tip, GCallback cb, StartMenu *m)
{
  GtkWidget *b = gtk_button_new_from_icon_name (icon, GTK_ICON_SIZE_LARGE_TOOLBAR);
  gtk_style_context_add_class (gtk_widget_get_style_context (b), "sm-session");
  /* Keep the button square so the radius makes a circle, not an oval. */
  gtk_widget_set_halign (b, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (b, GTK_ALIGN_CENTER);
  gtk_widget_set_tooltip_text (b, tip);
  gtk_widget_set_can_focus (b, FALSE);
  g_signal_connect (b, "clicked", cb, m);
  return b;
}

/* ---------- window lifecycle ---------- */

static void
on_active_changed (GObject *obj, GParamSpec *pspec, gpointer data)
{
  StartMenu *m = data;
  (void) pspec;
  if (!m->context_menu_open &&
      !gtk_window_is_active (GTK_WINDOW (obj)) &&
      gtk_widget_get_visible (m->window))
    start_menu_popdown (m);           /* click outside / focus lost */
}

static void
on_window_hide (GtkWidget *w, gpointer data)
{
  StartMenu *m = data;
  (void) w;
  m->last_hide_us = g_get_monotonic_time ();
  if (m->hidden_cb != NULL)
    m->hidden_cb (m->hidden_data);
}

static gboolean
reload_cb (gpointer data)
{
  StartMenu *m = data;
  AppModel *old = m->model;

  m->reload_id = 0;
  m->model = app_model_load ();
  rebuild_tabs (m);
  rebuild_list (m);                   /* drops every row that referenced `old` */
  app_model_free (old);
  return G_SOURCE_REMOVE;
}

static void
on_apps_changed (GAppInfoMonitor *mon, gpointer data)
{
  StartMenu *m = data;
  (void) mon;
  if (m->model != NULL && m->reload_id == 0)
    m->reload_id = g_timeout_add (750, reload_cb, m);   /* debounce bursts of installs */
}

static gboolean
idle_preload (gpointer data)
{
  ensure_model (data);
  return G_SOURCE_REMOVE;
}

static void
compute_effective_size (StartMenu *m, GtkWidget *attach, gint *out_w, gint *out_h)
{
  GdkDisplay *display = gtk_widget_get_display (m->window);
  GdkMonitor *mon = NULL;
  gint w = m->settings.popup_width;
  gint h = m->settings.popup_height;

  if (attach != NULL && gtk_widget_get_window (attach) != NULL)
    mon = gdk_display_get_monitor_at_window (display, gtk_widget_get_window (attach));
  else if (gtk_widget_get_window (m->window) != NULL)
    mon = gdk_display_get_monitor_at_window (display, gtk_widget_get_window (m->window));
  else
    mon = gdk_display_get_primary_monitor (display);

  if (mon == NULL)
    mon = gdk_display_get_monitor (display, 0);

  if (mon != NULL)
    {
      GdkRectangle wa;
      gdk_monitor_get_workarea (mon, &wa);
      if (wa.width > 0)
        w = MIN (w, wa.width);
      if (wa.height > 0)
        h = MIN (h, wa.height);
    }

  *out_w = MAX (w, SM_MIN_WIDTH);
  *out_h = MAX (h, SM_MIN_HEIGHT);
}

static void
apply_popup_size (StartMenu *m, GtkWidget *attach)
{
  gint w, h;
  compute_effective_size (m, attach, &w, &h);
  gtk_widget_set_size_request (m->card, w, h);
  gtk_window_resize (GTK_WINDOW (m->window), w, h);
}

StartMenu *
start_menu_new (XfcePanelPlugin *plugin)
{
  StartMenu *m = g_new0 (StartMenu, 1);
  GtkWidget *vbox, *header, *name, *footer, *sw_tabs, *btn_settings;
  GtkCssProvider *css;
  GdkScreen *screen;
  GdkVisual *visual;
  gchar *css_data;
  gint corner_radius;

  m->plugin = plugin;
  m->storage = storage_new ();
  m->tabs = g_ptr_array_new ();
  m->username = g_strdup (g_get_user_name ());
  m->view = VIEW_FAVORITES;
  {
    gchar *lv = NULL, *lc = NULL;
    settings_load_last_tab (plugin, &lv, &lc);
    m->last_view = view_kind_from_string (lv);
    m->last_category = lc;
    g_free (lv);
  }
  settings_set_defaults (&m->settings);

  m->window = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  gtk_window_set_decorated (GTK_WINDOW (m->window), FALSE);
  gtk_window_set_resizable (GTK_WINDOW (m->window), FALSE);
  gtk_window_set_skip_taskbar_hint (GTK_WINDOW (m->window), TRUE);
  gtk_window_set_skip_pager_hint (GTK_WINDOW (m->window), TRUE);
  gtk_window_set_keep_above (GTK_WINDOW (m->window), TRUE);
  gtk_window_set_type_hint (GTK_WINDOW (m->window), GDK_WINDOW_TYPE_HINT_DIALOG);
  gtk_window_stick (GTK_WINDOW (m->window));
  gtk_container_set_border_width (GTK_CONTAINER (m->window), 0);
  gtk_widget_set_name (m->window, "startmenu");
  gtk_style_context_add_class (gtk_widget_get_style_context (m->window), "startmenu");

  /* Rounded corners need an ARGB visual and a compositor. */
  screen = gtk_widget_get_screen (m->window);
  corner_radius = detect_theme_corner_radius (screen);
  visual = gdk_screen_get_rgba_visual (screen);
  if (visual != NULL && gdk_screen_is_composited (screen))
    {
      gtk_widget_set_visual (m->window, visual);
      gtk_widget_set_app_paintable (m->window, TRUE);
      gtk_style_context_add_class (gtk_widget_get_style_context (m->window), "composited");
      m->composited = TRUE;
    }

  css = gtk_css_provider_new ();
  css_data = g_strdup_printf (CSS_FMT, corner_radius);
  gtk_css_provider_load_from_data (css, css_data, -1, NULL);
  g_free (css_data);
  gtk_style_context_add_provider_for_screen (screen, GTK_STYLE_PROVIDER (css),
                                             GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref (css);

  m->card = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_style_context_add_class (gtk_widget_get_style_context (m->card), "startmenu-card");
  gtk_widget_set_size_request (m->card, m->settings.popup_width, m->settings.popup_height);
  gtk_container_add (GTK_CONTAINER (m->window), m->card);
  vbox = m->card;

  /* Header: search */
  header = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_style_context_add_class (gtk_widget_get_style_context (header), "startmenu-header");
  m->entry = gtk_search_entry_new ();
  gtk_entry_set_placeholder_text (GTK_ENTRY (m->entry), "Search apps");
  g_signal_connect (m->entry, "search-changed", G_CALLBACK (on_search_changed), m);
  g_signal_connect (m->entry, "activate", G_CALLBACK (on_search_activate), m);
  gtk_box_pack_start (GTK_BOX (header), m->entry, TRUE, TRUE, 0);
  gtk_box_pack_start (GTK_BOX (vbox), header, FALSE, FALSE, 0);

  /* Tab bar (horizontally scrollable, scrollbar hidden, wheel-scrollable) */
  sw_tabs = gtk_scrolled_window_new (NULL, NULL);
  m->tab_scroll = sw_tabs;
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (sw_tabs), GTK_POLICY_EXTERNAL, GTK_POLICY_NEVER);
  gtk_style_context_add_class (gtk_widget_get_style_context (sw_tabs), "startmenu-tabs");
  gtk_widget_add_events (sw_tabs, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
  g_signal_connect (sw_tabs, "scroll-event", G_CALLBACK (on_tab_scroll_event), m);
  m->tab_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 2);
  gtk_widget_add_events (m->tab_box, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
  g_signal_connect (m->tab_box, "size-allocate", G_CALLBACK (on_tab_box_size_allocate), m);
  gtk_container_add (GTK_CONTAINER (sw_tabs), m->tab_box);
  {
    GtkWidget *bar = gtk_event_box_new ();
    GtkWidget *overlay = gtk_overlay_new ();
    GtkGesture *drag = gtk_gesture_drag_new (sw_tabs);
    GtkAdjustment *h = gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (sw_tabs));

    gtk_event_controller_set_propagation_phase (GTK_EVENT_CONTROLLER (drag), GTK_PHASE_CAPTURE);
    g_signal_connect (drag, "drag-begin", G_CALLBACK (on_tab_drag_begin), m);
    g_signal_connect (drag, "drag-update", G_CALLBACK (on_tab_drag_update), m);
    g_object_set_data_full (G_OBJECT (sw_tabs), "drag", drag, g_object_unref);

    m->tab_prev = gtk_button_new_from_icon_name ("pan-start-symbolic", GTK_ICON_SIZE_MENU);
    m->tab_next = gtk_button_new_from_icon_name ("pan-end-symbolic", GTK_ICON_SIZE_MENU);
    for (int i = 0; i < 2; i++)
      {
        GtkWidget *arrow = i == 0 ? m->tab_prev : m->tab_next;
        gtk_button_set_relief (GTK_BUTTON (arrow), GTK_RELIEF_NONE);
        gtk_widget_set_can_focus (arrow, FALSE);
        gtk_style_context_add_class (gtk_widget_get_style_context (arrow), "sm-tab-arrow");
        gtk_widget_add_events (arrow, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
        g_signal_connect (arrow, "clicked", G_CALLBACK (on_tab_arrow_clicked), m);
        g_signal_connect (arrow, "scroll-event", G_CALLBACK (on_tab_scroll_event), m);
        gtk_widget_set_halign (arrow, i == 0 ? GTK_ALIGN_START : GTK_ALIGN_END);
        gtk_widget_set_no_show_all (arrow, TRUE);
        gtk_image_set_pixel_size (GTK_IMAGE (gtk_button_get_image (GTK_BUTTON (arrow))), 16);
        gtk_overlay_add_overlay (GTK_OVERLAY (overlay), arrow);
      }
    g_signal_connect (h, "value-changed", G_CALLBACK (update_tab_arrows), m);
    g_signal_connect (h, "changed", G_CALLBACK (update_tab_arrows), m);

    gtk_container_add (GTK_CONTAINER (overlay), sw_tabs);
    gtk_container_add (GTK_CONTAINER (bar), overlay);
    gtk_widget_add_events (bar, GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK);
    g_signal_connect (bar, "enter-notify-event", G_CALLBACK (on_tab_bar_crossing), m);
    g_signal_connect (bar, "leave-notify-event", G_CALLBACK (on_tab_bar_crossing), m);
    g_signal_connect (bar, "unmap", G_CALLBACK (on_tab_bar_unmap), m);
    gtk_box_pack_start (GTK_BOX (vbox), bar, FALSE, FALSE, 0);
  }

  /* Application views (List + Grid) */
  m->view_stack = gtk_stack_new ();
  gtk_stack_set_transition_type (GTK_STACK (m->view_stack), GTK_STACK_TRANSITION_TYPE_NONE);

  /* List view page */
  m->scrolled_list = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (m->scrolled_list),
                                  GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  m->list = gtk_list_box_new ();
  gtk_list_box_set_selection_mode (GTK_LIST_BOX (m->list), GTK_SELECTION_SINGLE);
  gtk_list_box_set_activate_on_single_click (GTK_LIST_BOX (m->list), TRUE);
  gtk_list_box_set_header_func (GTK_LIST_BOX (m->list), header_func, m, NULL);
  gtk_style_context_add_class (gtk_widget_get_style_context (m->list), "sm-applist");
  m->placeholder_list = gtk_label_new ("");
  gtk_label_set_justify (GTK_LABEL (m->placeholder_list), GTK_JUSTIFY_CENTER);
  gtk_style_context_add_class (gtk_widget_get_style_context (m->placeholder_list), "sm-empty");
  gtk_widget_show (m->placeholder_list);
  gtk_list_box_set_placeholder (GTK_LIST_BOX (m->list), m->placeholder_list);
  g_signal_connect (m->list, "row-activated", G_CALLBACK (on_row_activated), m);
  g_signal_connect (m->list, "button-press-event", G_CALLBACK (on_list_button_press), m);
  gtk_container_add (GTK_CONTAINER (m->scrolled_list), m->list);
  gtk_stack_add_named (GTK_STACK (m->view_stack), m->scrolled_list, "list");

  /* Grid view page */
  m->scrolled_grid = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (m->scrolled_grid),
                                  GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  m->grid_wrapper = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  m->grid_content = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  m->placeholder_grid = gtk_label_new ("");
  gtk_label_set_justify (GTK_LABEL (m->placeholder_grid), GTK_JUSTIFY_CENTER);
  gtk_style_context_add_class (gtk_widget_get_style_context (m->placeholder_grid), "sm-empty");
  gtk_widget_set_vexpand (m->placeholder_grid, TRUE);
  gtk_widget_set_valign (m->placeholder_grid, GTK_ALIGN_CENTER);
  gtk_box_pack_start (GTK_BOX (m->grid_wrapper), m->grid_content, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (m->grid_wrapper), m->placeholder_grid, TRUE, TRUE, 0);
  gtk_container_add (GTK_CONTAINER (m->scrolled_grid), m->grid_wrapper);
  gtk_stack_add_named (GTK_STACK (m->view_stack), m->scrolled_grid, "grid");

  gtk_box_pack_start (GTK_BOX (vbox), m->view_stack, TRUE, TRUE, 0);

  /* Footer: avatar + username + session buttons */
  footer = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_style_context_add_class (gtk_widget_get_style_context (footer), "startmenu-footer");
  m->avatar = gtk_drawing_area_new ();
  gtk_widget_set_size_request (m->avatar, AVATAR_SIZE, AVATAR_SIZE);
  gtk_widget_set_valign (m->avatar, GTK_ALIGN_CENTER);
  g_signal_connect (m->avatar, "draw", G_CALLBACK (avatar_draw), m);
  name = gtk_label_new (m->username);
  gtk_label_set_xalign (GTK_LABEL (name), 0.0);
  gtk_label_set_ellipsize (GTK_LABEL (name), PANGO_ELLIPSIZE_END);
  gtk_style_context_add_class (gtk_widget_get_style_context (name), "startmenu-username");
  btn_settings = session_button (themed_icon ("org.xfce.settings.manager", "preferences-desktop"), "Settings", G_CALLBACK (on_settings_clicked), m);
  m->btn_shutdown = session_button (themed_icon ("xfsm-shutdown", "system-shutdown"), "Shut down", G_CALLBACK (on_shutdown_clicked), m);
  m->btn_logout = session_button (themed_icon ("xfsm-logout", "system-log-out"), "Log out", G_CALLBACK (on_logout_clicked), m);
  if (!session_is_available ())
    {
      gtk_widget_set_sensitive (m->btn_shutdown, FALSE);
      gtk_widget_set_sensitive (m->btn_logout, FALSE);
      gtk_widget_set_tooltip_text (m->btn_shutdown, "Session manager unavailable");
      gtk_widget_set_tooltip_text (m->btn_logout, "Session manager unavailable");
    }
  gtk_box_pack_start (GTK_BOX (footer), m->avatar, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (footer), name, TRUE, TRUE, 0);
  gtk_box_pack_start (GTK_BOX (footer), btn_settings, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (footer), m->btn_shutdown, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (footer), m->btn_logout, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (vbox), footer, FALSE, FALSE, 0);

  gtk_widget_show_all (m->card);
  gtk_widget_hide (m->placeholder_grid);
  rebuild_tabs (m);

  g_signal_connect (m->window, "key-press-event", G_CALLBACK (on_key_press), m);
  g_signal_connect (m->window, "notify::is-active", G_CALLBACK (on_active_changed), m);
  g_signal_connect (m->window, "hide", G_CALLBACK (on_window_hide), m);

  m->monitor = g_app_info_monitor_get ();
  g_signal_connect (m->monitor, "changed", G_CALLBACK (on_apps_changed), m);
  g_idle_add (idle_preload, m);       /* keep panel startup fast; load apps when idle */
  return m;
}

void
start_menu_free (StartMenu *m)
{
  if (m == NULL)
    return;
  if (m->context_menu != NULL)
    gtk_widget_destroy (m->context_menu);
  if (m->tab_scroll_tick_id != 0)
    gtk_widget_remove_tick_callback (m->tab_scroll, m->tab_scroll_tick_id);
  if (m->reload_id != 0)
    g_source_remove (m->reload_id);
  g_source_remove_by_user_data (m);
  g_signal_handlers_disconnect_by_data (m->monitor, m);
  g_object_unref (m->monitor);
  gtk_widget_destroy (m->window);
  g_clear_pointer (&m->avatar_surface, cairo_surface_destroy);
  g_free (m->avatar_path);
  app_model_free (m->model);
  storage_free (m->storage);
  g_ptr_array_unref (m->tabs);
  g_free (m->category);
  g_free (m->last_category);
  g_free (m->username);
  g_free (m);
}

void
start_menu_apply_settings (StartMenu *m, const MenuSettings *settings)
{
  gboolean need_rebuild;

  if (m == NULL || settings == NULL)
    return;

  need_rebuild = (m->settings.display_mode != settings->display_mode ||
                  m->settings.grid_columns != settings->grid_columns ||
                  m->settings.group_by_category != settings->group_by_category ||
                  m->settings.icon_size != settings->icon_size);
  m->settings = *settings;
  apply_popup_size (m, NULL);

  if (need_rebuild && m->model != NULL)
    rebuild_list (m);

  if (gtk_widget_get_visible (m->window))
    {
      gint x, y;
      xfce_panel_plugin_position_widget (m->plugin, m->window, NULL, &x, &y);
      gtk_window_move (GTK_WINDOW (m->window), x, y);
    }
}

gboolean
start_menu_is_visible (StartMenu *m)
{
  return m != NULL && gtk_widget_get_visible (m->window);
}

void
start_menu_popup (StartMenu *m, GtkWidget *attach)
{
  gint x, y;

  ensure_model (m);
  if (load_avatar (m, m->avatar))
    gtk_widget_queue_draw (m->avatar);
  apply_startup_tab (m);
  apply_popup_size (m, attach);
  g_signal_handlers_block_by_func (m->entry, on_search_changed, m);
  gtk_entry_set_text (GTK_ENTRY (m->entry), "");
  g_signal_handlers_unblock_by_func (m->entry, on_search_changed, m);
  rebuild_list (m);
  update_tab_styles (m);

  /* Opens above/below/beside the panel and stays within the monitor. */
  xfce_panel_plugin_position_widget (m->plugin, m->window, attach, &x, &y);
  gtk_window_move (GTK_WINDOW (m->window), x, y);
  gtk_window_present_with_time (GTK_WINDOW (m->window), gtk_get_current_event_time ());
  gtk_widget_grab_focus (m->entry);
}

void
start_menu_popdown (StartMenu *m)
{
  if (gtk_widget_get_visible (m->window))
    gtk_widget_hide (m->window);
}

gboolean
start_menu_hidden_within (StartMenu *m, gint64 usec)
{
  return m->last_hide_us != 0 && (g_get_monotonic_time () - m->last_hide_us) < usec;
}

void
start_menu_set_hidden_callback (StartMenu *m, StartMenuHiddenFunc cb, gpointer data)
{
  m->hidden_cb = cb;
  m->hidden_data = data;
}
