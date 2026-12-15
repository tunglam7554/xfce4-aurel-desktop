#ifndef CC_CONTROLS_H
#define CC_CONTROLS_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

GtkWidget *cc_controls_new     (void);
void       cc_controls_refresh (GtkWidget *controls);

G_END_DECLS
#endif
