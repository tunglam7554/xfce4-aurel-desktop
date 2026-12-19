#include "auth.h"
#include <lightdm.h>

struct _Auth {
    LightDMGreeter *greeter;
    gboolean        preview;
    AuthCallbacks   cb;
    char           *preview_user;
    gboolean        preview_ok;
};

/* ---------- LightDM signal handlers ---------- */
static void on_show_prompt(LightDMGreeter *g, const gchar *text, LightDMPromptType type, gpointer ud)
{
    (void)g;
    Auth *a = ud;
    if (a->cb.on_prompt)
        a->cb.on_prompt(text, type == LIGHTDM_PROMPT_TYPE_SECRET, a->cb.user_data);
}

static void on_show_message(LightDMGreeter *g, const gchar *text, LightDMMessageType type, gpointer ud)
{
    (void)g;
    Auth *a = ud;
    if (a->cb.on_message)
        a->cb.on_message(text, type == LIGHTDM_MESSAGE_TYPE_ERROR, a->cb.user_data);
}

static void on_auth_complete(LightDMGreeter *g, gpointer ud)
{
    Auth *a = ud;
    if (a->cb.on_complete)
        a->cb.on_complete(lightdm_greeter_get_is_authenticated(g), a->cb.user_data);
}

/* ---------- lifecycle ---------- */
Auth *auth_new(gboolean preview, GError **err)
{
    Auth *a = g_new0(Auth, 1);
    a->preview = preview;
    if (preview) return a;

    a->greeter = lightdm_greeter_new();
    g_signal_connect(a->greeter, "show-prompt", G_CALLBACK(on_show_prompt), a);
    g_signal_connect(a->greeter, "show-message", G_CALLBACK(on_show_message), a);
    g_signal_connect(a->greeter, "authentication-complete", G_CALLBACK(on_auth_complete), a);
    if (!lightdm_greeter_connect_to_daemon_sync(a->greeter, err)) {
        g_object_unref(a->greeter);
        g_free(a);
        return NULL;
    }
    return a;
}

gboolean auth_is_preview(Auth *a) { return a->preview; }
void auth_set_callbacks(Auth *a, const AuthCallbacks *cb) { a->cb = *cb; }

/* ---------- lists ---------- */
static UserInfo *user_info(const char *n, const char *d, const char *img, const char *s)
{
    UserInfo *u = g_new0(UserInfo, 1);
    u->name = g_strdup(n);
    u->display_name = g_strdup(d && *d ? d : n);
    u->image = g_strdup(img);
    u->session = g_strdup(s);
    return u;
}

GPtrArray *auth_list_users(Auth *a)
{
    GPtrArray *arr = g_ptr_array_new();
    if (a->preview) {
        g_ptr_array_add(arr, user_info(g_get_user_name(), g_get_real_name(), NULL, "xfce"));
        g_ptr_array_add(arr, user_info("demo", "Demo User", NULL, "openbox"));
        return arr;
    }
    for (GList *l = lightdm_user_list_get_users(lightdm_user_list_get_instance()); l; l = l->next) {
        LightDMUser *u = l->data;
        g_ptr_array_add(arr, user_info(lightdm_user_get_name(u), lightdm_user_get_display_name(u),
                                       lightdm_user_get_image(u), lightdm_user_get_session(u)));
    }
    return arr;
}

GPtrArray *auth_list_sessions(Auth *a)
{
    GPtrArray *arr = g_ptr_array_new();
    if (a->preview) {
        const char *k[] = {"xfce", "openbox"}, *n[] = {"Xfce Session", "Openbox"};
        for (int i = 0; i < 2; i++) {
            SessionInfo *s = g_new0(SessionInfo, 1);
            s->key = g_strdup(k[i]); s->name = g_strdup(n[i]);
            g_ptr_array_add(arr, s);
        }
        return arr;
    }
    for (GList *l = lightdm_get_sessions(); l; l = l->next) {
        SessionInfo *s = g_new0(SessionInfo, 1);
        s->key = g_strdup(lightdm_session_get_key(l->data));
        s->name = g_strdup(lightdm_session_get_name(l->data));
        g_ptr_array_add(arr, s);
    }
    return arr;
}

GPtrArray *auth_list_languages(Auth *a)
{
    GPtrArray *arr = g_ptr_array_new();
    if (a->preview) {
        const char *c[] = {"en_US.utf8", "vi_VN.utf8"}, *n[] = {"English (US)", "Tiếng Việt"};
        for (int i = 0; i < 2; i++) {
            LangInfo *x = g_new0(LangInfo, 1);
            x->code = g_strdup(c[i]); x->name = g_strdup(n[i]);
            g_ptr_array_add(arr, x);
        }
        return arr;
    }
    for (GList *l = lightdm_get_languages(); l; l = l->next) {
        LightDMLanguage *lg = l->data;
        const char *terr = lightdm_language_get_territory(lg);
        LangInfo *x = g_new0(LangInfo, 1);
        x->code = g_strdup(lightdm_language_get_code(lg));
        x->name = terr && *terr
            ? g_strdup_printf("%s - %s", lightdm_language_get_name(lg), terr)
            : g_strdup(lightdm_language_get_name(lg));
        g_ptr_array_add(arr, x);
    }
    return arr;
}

const char *auth_current_language(Auth *a)
{
    if (a->preview) return "en_US.utf8";
    LightDMLanguage *l = lightdm_get_language();
    return l ? lightdm_language_get_code(l) : NULL;
}

const char *auth_default_session_hint(Auth *a)
{
    return a->preview ? "xfce" : lightdm_greeter_get_default_session_hint(a->greeter);
}

/* ---------- authentication ---------- */
static gboolean preview_prompt_cb(gpointer ud)
{
    Auth *a = ud;
    if (a->cb.on_prompt) a->cb.on_prompt("Password: ", TRUE, a->cb.user_data);
    return G_SOURCE_REMOVE;
}

void auth_begin(Auth *a, const char *username)
{
    if (a->preview) {
        g_free(a->preview_user);
        a->preview_user = g_strdup(username);
        g_timeout_add(150, preview_prompt_cb, a);
        return;
    }
    GError *e = NULL;
    lightdm_greeter_cancel_authentication(a->greeter, NULL); /* ignore: nothing to cancel */
    if (!lightdm_greeter_authenticate(a->greeter, username, &e)) {
        g_warning("authenticate failed: %s", e->message);
        if (a->cb.on_message) a->cb.on_message(e->message, TRUE, a->cb.user_data);
        g_error_free(e);
    }
}

static gboolean preview_complete_cb(gpointer ud)
{
    Auth *a = ud;
    if (a->cb.on_complete) a->cb.on_complete(a->preview_ok, a->cb.user_data);
    return G_SOURCE_REMOVE;
}

void auth_respond(Auth *a, const char *text)
{
    if (a->preview) {
        a->preview_ok = g_strcmp0(text, "demo") == 0;
        g_timeout_add(500, preview_complete_cb, a);
        return;
    }
    GError *e = NULL;
    if (!lightdm_greeter_respond(a->greeter, text, &e)) {
        g_warning("respond failed: %s", e->message);
        g_error_free(e);
    }
}

void auth_cancel(Auth *a)
{
    if (a->preview) return;
    lightdm_greeter_cancel_authentication(a->greeter, NULL);
}

gboolean auth_set_language(Auth *a, const char *code, GError **err)
{
    if (a->preview) { g_message("[preview] language -> %s", code); return TRUE; }
    return lightdm_greeter_set_language(a->greeter, code, err);
}

gboolean auth_start_session(Auth *a, const char *session, GError **err)
{
    if (a->preview) { g_message("[preview] would start session '%s'", session); return TRUE; }
    return lightdm_greeter_start_session_sync(a->greeter, session, err);
}

/* ---------- power ---------- */
gboolean auth_can_power(Auth *a, PowerAction act)
{
    if (a->preview) return TRUE;
    switch (act) {
    case POWER_SUSPEND:  return lightdm_get_can_suspend();
    case POWER_RESTART:  return lightdm_get_can_restart();
    case POWER_SHUTDOWN: return lightdm_get_can_shutdown();
    }
    return FALSE;
}

gboolean auth_power(Auth *a, PowerAction act, GError **err)
{
    if (a->preview) { g_message("[preview] power action %d", act); return TRUE; }
    switch (act) {
    case POWER_SUSPEND:  return lightdm_suspend(err);
    case POWER_RESTART:  return lightdm_restart(err);
    case POWER_SHUTDOWN: return lightdm_shutdown(err);
    }
    return FALSE;
}
