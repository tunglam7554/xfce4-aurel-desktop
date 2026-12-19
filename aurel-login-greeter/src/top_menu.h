#pragma once
#include <gtk/gtk.h>
#include "auth.h"

typedef struct _TopMenu TopMenu;

TopMenu   *top_menu_new(Auth *auth);
GtkWidget *top_menu_widget(TopMenu *tm);
const char *top_menu_get_session(TopMenu *tm);        /* key, never NULL after init */
void        top_menu_select_session(TopMenu *tm, const char *key); /* ignored if unknown */
