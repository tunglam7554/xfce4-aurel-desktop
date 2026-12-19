#pragma once
#include <glib.h>

typedef struct { char *name, *display_name, *image, *session; } UserInfo;
typedef struct { char *key, *name; } SessionInfo;
typedef struct { char *code, *name; } LangInfo;
typedef enum { POWER_SUSPEND, POWER_RESTART, POWER_SHUTDOWN } PowerAction;

typedef struct {
    void (*on_prompt)(const char *text, gboolean secret, gpointer ud);
    void (*on_message)(const char *text, gboolean is_error, gpointer ud);
    void (*on_complete)(gboolean authenticated, gpointer ud);
    gpointer user_data;
} AuthCallbacks;

typedef struct _Auth Auth;

/* preview == TRUE: no LightDM daemon needed; fake users, password is "demo". */
Auth      *auth_new(gboolean preview, GError **err);
gboolean   auth_is_preview(Auth *a);
void       auth_set_callbacks(Auth *a, const AuthCallbacks *cb);

GPtrArray *auth_list_users(Auth *a);      /* of UserInfo* */
GPtrArray *auth_list_sessions(Auth *a);   /* of SessionInfo* */
GPtrArray *auth_list_languages(Auth *a);  /* of LangInfo* */
const char *auth_current_language(Auth *a);
const char *auth_default_session_hint(Auth *a);

void       auth_begin(Auth *a, const char *username);
void       auth_respond(Auth *a, const char *text);
void       auth_cancel(Auth *a);
gboolean   auth_set_language(Auth *a, const char *code, GError **err);
gboolean   auth_start_session(Auth *a, const char *session, GError **err);

gboolean   auth_can_power(Auth *a, PowerAction act);
gboolean   auth_power(Auth *a, PowerAction act, GError **err);
