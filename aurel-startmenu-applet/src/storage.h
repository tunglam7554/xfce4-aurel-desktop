#ifndef SM_STORAGE_H
#define SM_STORAGE_H
#include <glib.h>

typedef struct _Storage Storage;

Storage   *storage_new (void);
void       storage_free (Storage *s);

gboolean   storage_is_favorite (Storage *s, const gchar *id);
void       storage_set_favorite (Storage *s, const gchar *id, gboolean favorite);
void       storage_add_recent (Storage *s, const gchar *id);

/* Arrays of desktop-file ids (gchar *), owned by the storage. */
GPtrArray *storage_favorites (Storage *s);
GPtrArray *storage_recent (Storage *s);

#endif
