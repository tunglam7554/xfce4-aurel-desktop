/* Application discovery through GIO / XDG desktop entries. */
#include "app-model.h"
#include <string.h>

static const struct { const gchar *xdg; const gchar *label; } CATEGORY_MAP[] = {
  { "Development", "Development" },
  { "Education",   "Education"   },
  { "Science",     "Education"   },
  { "Game",        "Games"       },
  { "Graphics",    "Graphics"    },
  { "Network",     "Internet"    },
  { "AudioVideo",  "Multimedia"  },
  { "Audio",       "Multimedia"  },
  { "Video",       "Multimedia"  },
  { "Office",      "Office"      },
  { "System",      "System"      },
  { "Utility",     "Accessories" },
};

static const gchar *
map_category (const gchar *categories, gboolean *is_settings)
{
  const gchar *result = "Other";
  gchar **v;

  *is_settings = FALSE;
  if (categories == NULL)
    return result;

  v = g_strsplit (categories, ";", -1);
  for (gint j = 0; v[j] != NULL; j++)
    if (g_strcmp0 (v[j], "Settings") == 0 || g_strcmp0 (v[j], "DesktopSettings") == 0 ||
        g_strcmp0 (v[j], "HardwareSettings") == 0)
      *is_settings = TRUE;

  for (guint i = 0; i < G_N_ELEMENTS (CATEGORY_MAP) && g_strcmp0 (result, "Other") == 0; i++)
    for (gint j = 0; v[j] != NULL; j++)
      if (g_strcmp0 (CATEGORY_MAP[i].xdg, v[j]) == 0)
        {
          result = CATEGORY_MAP[i].label;
          break;
        }
  g_strfreev (v);
  return result;
}

static void
app_entry_free (gpointer data)
{
  AppEntry *e = data;
  g_object_unref (e->info);
  g_free (e->id);
  g_free (e->name);
  g_free (e->description);
  g_free (e->category);
  g_free (e->name_key);
  g_free (e->desc_key);
  g_free (e);
}

static gint
category_cmp (const gchar *a, const gchar *b)
{
  gboolean ao = g_strcmp0 (a, "Other") == 0, bo = g_strcmp0 (b, "Other") == 0;
  if (ao != bo)
    return ao ? 1 : -1;
  return g_utf8_collate (a, b);
}

static gint
entry_cmp (gconstpointer pa, gconstpointer pb)
{
  const AppEntry *a = *(AppEntry * const *) pa, *b = *(AppEntry * const *) pb;
  gint c = category_cmp (a->category, b->category);
  return c != 0 ? c : g_utf8_collate (a->name_key, b->name_key);
}

static gint
string_cmp (gconstpointer pa, gconstpointer pb)
{
  return category_cmp (*(gchar * const *) pa, *(gchar * const *) pb);
}

AppModel *
app_model_load (void)
{
  AppModel *m = g_new0 (AppModel, 1);
  GHashTable *seen = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
  GHashTable *cats = g_hash_table_new (g_str_hash, g_str_equal);
  GList *all = g_app_info_get_all ();

  m->apps = g_ptr_array_new_with_free_func (app_entry_free);
  m->categories = g_ptr_array_new_with_free_func (g_free);
  m->by_id = g_hash_table_new (g_str_hash, g_str_equal);

  for (GList *l = all; l != NULL; l = l->next)
    {
      GAppInfo *ai = l->data;
      GDesktopAppInfo *info;
      const gchar *id, *name, *desc, *generic;
      const gchar * const *kw;
      gchar *name_key, *dedupe, *keys;
      GString *dk;
      AppEntry *e;
      gboolean settings;

      if (!G_IS_DESKTOP_APP_INFO (ai) || !g_app_info_should_show (ai))
        continue;
      id = g_app_info_get_id (ai);
      name = g_app_info_get_display_name (ai);
      if (id == NULL || name == NULL || name[0] == '\0')
        continue;

      /* Duplicates: same name AND same command line (different .desktop ids). */
      name_key = g_utf8_casefold (name, -1);
      dedupe = g_strdup_printf ("%s|%s", name_key, g_app_info_get_commandline (ai) ?: "");
      if (g_hash_table_contains (seen, dedupe))
        {
          g_free (dedupe);
          g_free (name_key);
          continue;
        }
      g_hash_table_add (seen, dedupe);

      info = G_DESKTOP_APP_INFO (ai);
      e = g_new0 (AppEntry, 1);
      e->info = g_object_ref (info);
      e->id = g_strdup (id);
      e->name = g_strdup (name);
      e->name_key = name_key;
      desc = g_app_info_get_description (ai);
      generic = g_desktop_app_info_get_generic_name (info);
      e->description = g_strdup ((desc != NULL && desc[0]) ? desc : generic);
      e->category = g_strdup (map_category (g_desktop_app_info_get_categories (info), &settings));
      e->is_settings = settings;
      if (settings)
        {
          g_free (e->category);
          e->category = g_strdup ("Settings");
        }

      dk = g_string_new (desc);
      if (generic != NULL)
        g_string_append_printf (dk, " %s", generic);
      kw = g_desktop_app_info_get_keywords (info);
      for (; kw != NULL && *kw != NULL; kw++)
        g_string_append_printf (dk, " %s", *kw);
      keys = g_utf8_casefold (dk->str, -1);
      g_string_free (dk, TRUE);
      e->desc_key = keys;

      g_ptr_array_add (m->apps, e);
    }
  g_list_free_full (all, g_object_unref);
  g_hash_table_destroy (seen);

  g_ptr_array_sort (m->apps, entry_cmp);
  for (guint i = 0; i < m->apps->len; i++)
    {
      AppEntry *e = g_ptr_array_index (m->apps, i);
      g_hash_table_insert (m->by_id, e->id, e);
      if (!e->is_settings && !g_hash_table_contains (cats, e->category))
        {
          g_hash_table_add (cats, e->category);
          g_ptr_array_add (m->categories, g_strdup (e->category));
        }
    }
  g_ptr_array_sort (m->categories, string_cmp);
  g_hash_table_destroy (cats);
  return m;
}

void
app_model_free (AppModel *m)
{
  if (m == NULL)
    return;
  g_hash_table_destroy (m->by_id);
  g_ptr_array_unref (m->categories);
  g_ptr_array_unref (m->apps);
  g_free (m);
}

AppEntry *
app_model_lookup (AppModel *m, const gchar *id)
{
  return g_hash_table_lookup (m->by_id, id);
}

gint
app_entry_match_score (const AppEntry *e, const gchar *q)
{
  const gchar *hit;

  if (g_str_has_prefix (e->name_key, q))
    return 100;
  hit = strstr (e->name_key, q);
  if (hit != NULL)
    return (hit > e->name_key && hit[-1] == ' ') ? 80 : 60;
  if (e->desc_key != NULL && strstr (e->desc_key, q) != NULL)
    return 30;
  return 0;
}
