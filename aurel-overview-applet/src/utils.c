#include "utils.h"
#include <math.h>
#include <string.h>
#include <gio/gdesktopappinfo.h>

void
utils_rounded_rect (cairo_t *cr, double x, double y, double w, double h, double r)
{
  cairo_new_sub_path (cr);
  cairo_arc (cr, x + w - r, y + r, r, -M_PI / 2, 0);
  cairo_arc (cr, x + w - r, y + h - r, r, 0, M_PI / 2);
  cairo_arc (cr, x + r, y + h - r, r, M_PI / 2, M_PI);
  cairo_arc (cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
  cairo_close_path (cr);
}

WnckHandle *
utils_wnck_handle (void)
{
  static WnckHandle *handle = NULL;

  if (handle == NULL)
    handle = wnck_handle_new (WNCK_CLIENT_TYPE_PAGER);
  return handle;
}

static gboolean
menu_destroy_idle (gpointer menu)
{
  gtk_widget_destroy (GTK_WIDGET (menu));
  g_object_unref (menu);
  return G_SOURCE_REMOVE;
}

/* Destroy later, not inside "selection-done": the chosen item's "activate"
 * handler may still need the menu's data. */
static void
menu_done (GtkMenuShell *shell, gpointer unused)
{
  (void) unused;
  g_idle_add (menu_destroy_idle, shell);
}

void
utils_menu_popup (GtkWidget *menu, const GdkEvent *ev, GtkWidget *anchor)
{
  g_object_ref_sink (menu);
  g_signal_connect (menu, "selection-done", G_CALLBACK (menu_done), NULL);
  gtk_widget_show_all (menu);
  if (ev != NULL)
    gtk_menu_popup_at_pointer (GTK_MENU (menu), ev);
  else
    gtk_menu_popup_at_widget (GTK_MENU (menu), anchor, GDK_GRAVITY_CENTER,
                              GDK_GRAVITY_NORTH_WEST, NULL);
}

/* ---------- application icons from the system icon theme ---------- */

static GHashTable  *app_icons;     /* lowercase key -> GIcon (owned) */
static GHashTable  *icon_cache;    /* "class|inst|size|scale" -> GdkPixbuf */
static GAppInfoMonitor *app_monitor;
static gboolean     theme_hooked;

static void
icons_flush (void)
{
  if (icon_cache != NULL)
    g_hash_table_remove_all (icon_cache);
}

static void
apps_flush (void)
{
  if (app_icons != NULL)
    g_clear_pointer (&app_icons, g_hash_table_destroy);
  icons_flush ();
}

static void
on_theme_changed (GtkIconTheme *theme, gpointer data)
{
  (void) theme; (void) data;
  icons_flush ();
}

static void
on_apps_changed (GAppInfoMonitor *m, gpointer data)
{
  (void) m; (void) data;
  apps_flush ();
}

static void
app_icons_add (GHashTable *t, const gchar *key, GIcon *icon)
{
  gchar *k;

  if (key == NULL || *key == '\0')
    return;
  k = g_ascii_strdown (key, -1);
  if (!g_hash_table_contains (t, k))
    g_hash_table_insert (t, k, g_object_ref (icon));
  else
    g_free (k);
}

/* One pass over installed applications: index them by StartupWMClass, by
 * desktop file id and by executable name, all lowercase. */
static void
app_icons_build (void)
{
  GList *apps = g_app_info_get_all (), *l;

  app_icons = g_hash_table_new_full (g_str_hash, g_str_equal, g_free,
                                     g_object_unref);
  for (l = apps; l != NULL; l = l->next)
    {
      GAppInfo *ai = l->data;
      GIcon *icon = g_app_info_get_icon (ai);
      const gchar *id, *wmclass, *exe;
      gchar *base = NULL;

      if (icon == NULL)
        continue;
      if (G_IS_DESKTOP_APP_INFO (ai))
        {
          wmclass = g_desktop_app_info_get_startup_wm_class (G_DESKTOP_APP_INFO (ai));
          app_icons_add (app_icons, wmclass, icon);
        }
      id = g_app_info_get_id (ai);
      if (id != NULL)
        {
          base = g_strdup (id);
          if (g_str_has_suffix (base, ".desktop"))
            base[strlen (base) - 8] = '\0';
          app_icons_add (app_icons, base, icon);
          g_free (base);
        }
      exe = g_app_info_get_executable (ai);
      if (exe != NULL)
        {
          base = g_path_get_basename (exe);
          app_icons_add (app_icons, base, icon);
          g_free (base);
        }
    }
  g_list_free_full (apps, g_object_unref);

  if (app_monitor == NULL)
    {
      app_monitor = g_app_info_monitor_get ();
      g_signal_connect (app_monitor, "changed", G_CALLBACK (on_apps_changed), NULL);
    }
}

static GdkPixbuf *
load_gicon (GIcon *icon, gint size, gint scale)
{
  GtkIconInfo *info = gtk_icon_theme_lookup_by_gicon_for_scale (
      gtk_icon_theme_get_default (), icon, size, scale,
      GTK_ICON_LOOKUP_FORCE_SIZE);
  GdkPixbuf *pb;

  if (info == NULL)
    return NULL;
  pb = gtk_icon_info_load_icon (info, NULL);
  g_object_unref (info);
  return pb;
}

GdkPixbuf *
utils_window_icon (WnckWindow *win, gint size, gint scale)
{
  const gchar *cls = wnck_window_get_class_group_name (win);
  const gchar *inst = wnck_window_get_class_instance_name (win);
  gchar *key, *k1 = NULL, *k2 = NULL;
  GdkPixbuf *pb = NULL;
  gpointer found = NULL;

  scale = MAX (1, scale);
  if (!theme_hooked)
    {
      theme_hooked = TRUE;
      g_signal_connect (gtk_icon_theme_get_default (), "changed",
                        G_CALLBACK (on_theme_changed), NULL);
    }
  if (icon_cache == NULL)
    icon_cache = g_hash_table_new_full (g_str_hash, g_str_equal, g_free,
                                        g_object_unref);

  key = g_strdup_printf ("%s|%s|%d|%d", cls ? cls : "", inst ? inst : "",
                         size, scale);
  if (g_hash_table_lookup_extended (icon_cache, key, NULL, &found))
    {
      g_free (key);
      if (found != NULL)
        return found;
      return wnck_window_get_icon (win);   /* cached miss: use the window's own */
    }

  if (app_icons == NULL)
    app_icons_build ();
  k1 = cls ? g_ascii_strdown (cls, -1) : NULL;
  k2 = inst ? g_ascii_strdown (inst, -1) : NULL;
  {
    const gchar *names[2] = { k1, k2 };
    gint i;

    for (i = 0; i < 2 && pb == NULL; i++)
      {
        GIcon *icon;

        if (names[i] == NULL || *names[i] == '\0')
          continue;
        icon = g_hash_table_lookup (app_icons, names[i]);
        if (icon != NULL)
          pb = load_gicon (icon, size, scale);
        /* No desktop file matched: the class name is often an icon name. */
        if (pb == NULL &&
            gtk_icon_theme_has_icon (gtk_icon_theme_get_default (), names[i]))
          {
            GIcon *by_name = g_themed_icon_new (names[i]);
            pb = load_gicon (by_name, size, scale);
            g_object_unref (by_name);
          }
      }
  }
  g_free (k1);
  g_free (k2);

  g_hash_table_insert (icon_cache, key, pb);   /* NULL = remembered miss */
  return pb != NULL ? pb : wnck_window_get_icon (win);
}
