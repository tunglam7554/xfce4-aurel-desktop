#ifndef SM_APP_MODEL_H
#define SM_APP_MODEL_H
#include <gio/gio.h>
#include <gio/gdesktopappinfo.h>

typedef struct {
  GDesktopAppInfo *info;
  gchar    *id;          /* desktop-file id, e.g. "firefox.desktop" */
  gchar    *name;
  gchar    *description; /* Comment=, else GenericName=; may be NULL */
  gchar    *category;    /* display category ("Internet", ..., "Settings") */
  gchar    *name_key;    /* casefolded name */
  gchar    *desc_key;    /* casefolded description + generic name + keywords */
  gboolean  is_settings;
} AppEntry;

typedef struct {
  GPtrArray  *apps;        /* AppEntry*, sorted by category then name */
  GPtrArray  *categories;  /* gchar*, non-Settings categories that contain apps */
  GHashTable *by_id;       /* id -> AppEntry* (borrowed) */
} AppModel;

AppModel *app_model_load (void);
void      app_model_free (AppModel *m);
AppEntry *app_model_lookup (AppModel *m, const gchar *id);

/* 0 = no match; higher is better. `query` must already be casefolded. */
gint      app_entry_match_score (const AppEntry *e, const gchar *query);

#endif
