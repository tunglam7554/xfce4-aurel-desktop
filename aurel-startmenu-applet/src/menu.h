#ifndef SM_MENU_H
#define SM_MENU_H
#include <gtk/gtk.h>
#include <libxfce4panel/libxfce4panel.h>
#include "settings.h"

typedef struct _StartMenu StartMenu;
typedef void (*StartMenuHiddenFunc) (gpointer data);

StartMenu *start_menu_new (XfcePanelPlugin *plugin);
void       start_menu_free (StartMenu *m);
void       start_menu_popup (StartMenu *m, GtkWidget *attach);
void       start_menu_popdown (StartMenu *m);
gboolean   start_menu_is_visible (StartMenu *m);
void       start_menu_apply_settings (StartMenu *m, const MenuSettings *settings);
gboolean   start_menu_hidden_within (StartMenu *m, gint64 usec);
void       start_menu_set_hidden_callback (StartMenu *m, StartMenuHiddenFunc cb, gpointer data);

#endif
