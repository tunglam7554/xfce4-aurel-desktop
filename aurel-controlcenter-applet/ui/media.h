#ifndef CC_MEDIA_H
#define CC_MEDIA_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

GtkWidget *cc_media_new     (void);
void       cc_media_refresh (GtkWidget *media);

G_END_DECLS
#endif
