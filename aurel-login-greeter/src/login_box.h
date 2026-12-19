#pragma once
#include <gtk/gtk.h>
#include "auth.h"
#include "config.h"

typedef struct _LoginBox LoginBox;

typedef struct {
    void (*on_user_selected)(const UserInfo *user, gpointer ud);
    void (*on_authenticated)(const UserInfo *user, gpointer ud);
    gpointer user_data;
} LoginBoxCallbacks;

LoginBox  *login_box_new(GreeterConfig *cfg, Auth *auth, GPtrArray *users, const LoginBoxCallbacks *cb);
GtkWidget *login_box_widget(LoginBox *lb);
void       login_box_show_error(LoginBox *lb, const char *msg);
