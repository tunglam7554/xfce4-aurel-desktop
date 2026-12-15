/* Favorites and recent-launch persistence (GKeyFile in the XDG config dir). */
#include "storage.h"
#include <string.h>

#define MAX_RECENT 15

struct _Storage {
  gchar     *path;
  GPtrArray *favorites;
  GPtrArray *recent;
};

static gint
index_of (GPtrArray *a, const gchar *id)
{
  for (guint i = 0; i < a->len; i++)
    if (g_strcmp0 (g_ptr_array_index (a, i), id) == 0)
      return (gint) i;
  return -1;
}

static void
load_list (GKeyFile *kf, const gchar *key, GPtrArray *out)
{
  gsize n = 0;
  gchar **v = g_key_file_get_string_list (kf, "State", key, &n, NULL);
  if (v == NULL)
    return;
  for (gsize i = 0; i < n; i++)
    if (v[i][0] != '\0' && index_of (out, v[i]) < 0)
      g_ptr_array_add (out, g_strdup (v[i]));
  g_strfreev (v);
}

static void
save (Storage *s)
{
  GKeyFile *kf = g_key_file_new ();
  GError *err = NULL;
  gchar *dir = g_path_get_dirname (s->path);

  g_key_file_set_string_list (kf, "State", "favorites",
                              (const gchar * const *) s->favorites->pdata, s->favorites->len);
  g_key_file_set_string_list (kf, "State", "recent",
                              (const gchar * const *) s->recent->pdata, s->recent->len);

  g_mkdir_with_parents (dir, 0700);
  if (!g_key_file_save_to_file (kf, s->path, &err))
    {
      g_warning ("Could not save state to %s: %s", s->path, err->message);
      g_error_free (err);
    }
  g_free (dir);
  g_key_file_free (kf);
}

Storage *
storage_new (void)
{
  Storage *s = g_new0 (Storage, 1);
  GKeyFile *kf = g_key_file_new ();

  s->path = g_build_filename (g_get_user_config_dir (), "xfce4", "panel", "startmenu-state.ini", NULL);
  s->favorites = g_ptr_array_new_with_free_func (g_free);
  s->recent = g_ptr_array_new_with_free_func (g_free);

  /* Missing or corrupt file simply means "no state yet". */
  if (g_key_file_load_from_file (kf, s->path, G_KEY_FILE_NONE, NULL))
    {
      load_list (kf, "favorites", s->favorites);
      load_list (kf, "recent", s->recent);
    }
  g_key_file_free (kf);

  while (s->recent->len > MAX_RECENT)
    g_ptr_array_remove_index (s->recent, s->recent->len - 1);
  return s;
}

void
storage_free (Storage *s)
{
  if (s == NULL)
    return;
  g_ptr_array_unref (s->favorites);
  g_ptr_array_unref (s->recent);
  g_free (s->path);
  g_free (s);
}

gboolean
storage_is_favorite (Storage *s, const gchar *id)
{
  return index_of (s->favorites, id) >= 0;
}

void
storage_set_favorite (Storage *s, const gchar *id, gboolean favorite)
{
  gint idx = index_of (s->favorites, id);

  if (favorite && idx < 0)
    g_ptr_array_add (s->favorites, g_strdup (id));
  else if (!favorite && idx >= 0)
    g_ptr_array_remove_index (s->favorites, (guint) idx);
  else
    return;
  save (s);
}

void
storage_add_recent (Storage *s, const gchar *id)
{
  gint idx = index_of (s->recent, id);

  if (idx == 0)
    return;
  if (idx > 0)
    g_ptr_array_remove_index (s->recent, (guint) idx);
  g_ptr_array_insert (s->recent, 0, g_strdup (id));
  while (s->recent->len > MAX_RECENT)
    g_ptr_array_remove_index (s->recent, s->recent->len - 1);
  save (s);
}

GPtrArray *storage_favorites (Storage *s) { return s->favorites; }
GPtrArray *storage_recent (Storage *s)    { return s->recent; }
