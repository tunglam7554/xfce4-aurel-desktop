#ifndef OVERVIEW_H
#define OVERVIEW_H
#include <gtk/gtk.h>

typedef struct _Overview Overview;
typedef void (*OverviewClosedFunc) (gpointer data);

Overview *overview_new        (OverviewClosedFunc closed_cb, gpointer data);
void      overview_show       (Overview *ov, GtkWidget *anchor);
void      overview_hide       (Overview *ov);
gboolean  overview_is_visible (Overview *ov);
void      overview_free       (Overview *ov);

#endif
