/*
 * Presentation of the two-step login screen: the user list and the
 * per-user password page. Authentication stays in the greeter itself.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GREETER_LOGIN_SCREEN_H
#define GREETER_LOGIN_SCREEN_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

void greeter_login_screen_init (GtkBuilder *builder);

/* Show the user list, focusing @username or else the last shown user */
void greeter_login_screen_show_users (const gchar *username);

/* Show the password page for a row of the user model ("*other" and "*guest" included) */
void greeter_login_screen_show_login (const gchar *username);

/* Re-mask the password; offer the reveal button only for secret prompts */
void greeter_login_screen_set_prompt_secret (gboolean secret);

G_END_DECLS

#endif /* GREETER_LOGIN_SCREEN_H */
