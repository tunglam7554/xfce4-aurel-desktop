#include "login_box.h"
#include "avatar.h"

struct _LoginBox {
    GreeterConfig    *cfg;
    Auth             *auth;
    GPtrArray        *users;
    LoginBoxCallbacks cb;

    GtkWidget *stack;
    GtkWidget *avatar_holder;
    GtkWidget *back_btn;
    GtkWidget *name_label;
    GtkWidget *entry;
    GtkWidget *message;
    const UserInfo *current;
};

static void set_message(LoginBox *lb, const char *text, gboolean error)
{
    GtkStyleContext *sc = gtk_widget_get_style_context(lb->message);
    if (error) gtk_style_context_add_class(sc, "error");
    else       gtk_style_context_remove_class(sc, "error");
    gtk_label_set_text(GTK_LABEL(lb->message), text ? text : "");
}

/* ---------- shake animation (GTK3 CSS has no @keyframes) ---------- */
typedef struct { GtkWidget *w; int step; } Shake;
static gboolean shake_tick(gpointer ud)
{
    static const int offs[] = {14, -14, 10, -10, 5, -5, 0};
    Shake *s = ud;
    gtk_widget_set_margin_start(s->w, offs[s->step] > 0 ? offs[s->step] : 0);
    gtk_widget_set_margin_end(s->w, offs[s->step] < 0 ? -offs[s->step] : 0);
    if (++s->step >= (int)G_N_ELEMENTS(offs)) { g_free(s); return G_SOURCE_REMOVE; }
    return G_SOURCE_CONTINUE;
}
static void shake(GtkWidget *w)
{
    Shake *s = g_new0(Shake, 1);
    s->w = w;
    g_timeout_add(40, shake_tick, s);
}

/* ---------- auth callbacks ---------- */
static void on_prompt(const char *text, gboolean secret, gpointer ud)
{
    LoginBox *lb = ud;
    gtk_entry_set_visibility(GTK_ENTRY(lb->entry), !secret);
    if (secret) {
        gtk_entry_set_placeholder_text(GTK_ENTRY(lb->entry), _("Password"));
    } else {
        char *t = g_strstrip(g_strdup(text));
        gtk_entry_set_placeholder_text(GTK_ENTRY(lb->entry), t);
        g_free(t);
    }
    gtk_entry_set_text(GTK_ENTRY(lb->entry), "");
    gtk_widget_set_sensitive(lb->entry, TRUE);
    gtk_widget_grab_focus(lb->entry);
}

static void on_message(const char *text, gboolean is_error, gpointer ud)
{
    set_message(ud, text, is_error);
}

static void on_complete(gboolean ok, gpointer ud)
{
    LoginBox *lb = ud;
    if (!lb->current) return;
    if (ok) {
        set_message(lb, "", FALSE);
        if (lb->cb.on_authenticated) lb->cb.on_authenticated(lb->current, lb->cb.user_data);
        return;
    }
    set_message(lb, _("Incorrect password, please try again."), TRUE);
    shake(lb->entry);
    gtk_widget_set_sensitive(lb->entry, FALSE);
    auth_begin(lb->auth, lb->current->name); /* new prompt arrives via on_prompt */
}

/* ---------- views ---------- */
static void show_auth(LoginBox *lb, const UserInfo *u)
{
    lb->current = u;

    GList *kids = gtk_container_get_children(GTK_CONTAINER(lb->avatar_holder));
    for (GList *l = kids; l; l = l->next) gtk_widget_destroy(l->data);
    g_list_free(kids);
    GtkWidget *av = avatar_new(u->image, u->display_name, lb->cfg->avatar_size);
    gtk_container_add(GTK_CONTAINER(lb->avatar_holder), av);
    gtk_widget_show(av);

    gtk_label_set_text(GTK_LABEL(lb->name_label), u->display_name);
    set_message(lb, "", FALSE);
    gtk_entry_set_text(GTK_ENTRY(lb->entry), "");
    gtk_widget_set_sensitive(lb->entry, FALSE);

    if (lb->cb.on_user_selected) lb->cb.on_user_selected(u, lb->cb.user_data);
    gtk_stack_set_visible_child_name(GTK_STACK(lb->stack), "auth");
    auth_begin(lb->auth, u->name);
}

static void on_user_clicked(GtkButton *b, gpointer ud)
{
    LoginBox *lb = ud;
    show_auth(lb, g_object_get_data(G_OBJECT(b), "user"));
}

static void on_back(GtkButton *b, gpointer ud)
{
    (void)b;
    LoginBox *lb = ud;
    auth_cancel(lb->auth);
    lb->current = NULL;
    gtk_stack_set_visible_child_name(GTK_STACK(lb->stack), "users");
}

static void on_entry_activate(GtkEntry *e, gpointer ud)
{
    LoginBox *lb = ud;
    char *text = g_strdup(gtk_entry_get_text(e));
    gtk_widget_set_sensitive(lb->entry, FALSE);
    set_message(lb, "", FALSE);
    auth_respond(lb->auth, text);
    gtk_entry_set_text(e, "");
    g_free(text);
}

/* ---------- construction ---------- */
static GtkWidget *build_user_picker(LoginBox *lb)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 32);
    gtk_widget_set_halign(box, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(box, GTK_ALIGN_CENTER);
    for (guint i = 0; i < lb->users->len; i++) {
        UserInfo *u = g_ptr_array_index(lb->users, i);
        GtkWidget *btn = gtk_button_new();
        gtk_button_set_relief(GTK_BUTTON(btn), GTK_RELIEF_NONE);
        gtk_style_context_add_class(gtk_widget_get_style_context(btn), "user-tile");
        GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
        gtk_box_pack_start(GTK_BOX(v), avatar_new(u->image, u->display_name, lb->cfg->avatar_size), FALSE, FALSE, 0);
        GtkWidget *name = gtk_label_new(u->display_name);
        gtk_style_context_add_class(gtk_widget_get_style_context(name), "login-name");
        gtk_box_pack_start(GTK_BOX(v), name, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(btn), v);
        g_object_set_data(G_OBJECT(btn), "user", u);
        g_signal_connect(btn, "clicked", G_CALLBACK(on_user_clicked), lb);
        gtk_box_pack_start(GTK_BOX(box), btn, FALSE, FALSE, 0);
    }
    return box;
}

static GtkWidget *build_auth_page(LoginBox *lb)
{
    GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_halign(v, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(v, GTK_ALIGN_CENTER);

    lb->avatar_holder = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_pack_start(GTK_BOX(v), lb->avatar_holder, FALSE, FALSE, 0);

    /* [‹] Display Name */
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_halign(row, GTK_ALIGN_CENTER);
    lb->back_btn = gtk_button_new_from_icon_name("go-previous-symbolic", GTK_ICON_SIZE_BUTTON);
    gtk_button_set_relief(GTK_BUTTON(lb->back_btn), GTK_RELIEF_NONE);
    gtk_style_context_add_class(gtk_widget_get_style_context(lb->back_btn), "back-button");
    gtk_widget_set_valign(lb->back_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_no_show_all(lb->back_btn, TRUE);
    if (lb->users->len > 1) gtk_widget_show(lb->back_btn);
    g_signal_connect(lb->back_btn, "clicked", G_CALLBACK(on_back), lb);
    gtk_box_pack_start(GTK_BOX(row), lb->back_btn, FALSE, FALSE, 0);

    lb->name_label = gtk_label_new("");
    gtk_style_context_add_class(gtk_widget_get_style_context(lb->name_label), "login-name");
    gtk_box_pack_start(GTK_BOX(row), lb->name_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(v), row, FALSE, FALSE, 4);

    lb->entry = gtk_entry_new();
    gtk_widget_set_size_request(lb->entry, 280, -1);
    gtk_widget_set_halign(lb->entry, GTK_ALIGN_CENTER);
    gtk_entry_set_visibility(GTK_ENTRY(lb->entry), FALSE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(lb->entry), _("Password"));
    gtk_style_context_add_class(gtk_widget_get_style_context(lb->entry), "login-entry");
    g_signal_connect(lb->entry, "activate", G_CALLBACK(on_entry_activate), lb);
    gtk_box_pack_start(GTK_BOX(v), lb->entry, FALSE, FALSE, 0);

    lb->message = gtk_label_new("");
    gtk_label_set_line_wrap(GTK_LABEL(lb->message), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(lb->message), 36);
    gtk_label_set_justify(GTK_LABEL(lb->message), GTK_JUSTIFY_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(lb->message), "login-message");
    gtk_box_pack_start(GTK_BOX(v), lb->message, FALSE, FALSE, 0);

    /* TODO: auth-method icons under the entry (fingerprint, etc.) */
    return v;
}

LoginBox *login_box_new(GreeterConfig *cfg, Auth *auth, GPtrArray *users, const LoginBoxCallbacks *cb)
{
    LoginBox *lb = g_new0(LoginBox, 1);
    lb->cfg = cfg; lb->auth = auth; lb->users = users; lb->cb = *cb;

    lb->stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(lb->stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(lb->stack), 250);
    gtk_stack_add_named(GTK_STACK(lb->stack), build_user_picker(lb), "users");
    gtk_stack_add_named(GTK_STACK(lb->stack), build_auth_page(lb), "auth");

    AuthCallbacks acb = { on_prompt, on_message, on_complete, lb };
    auth_set_callbacks(auth, &acb);
    return lb;
}

/* Called once the widget tree is shown: single user -> straight to password. */
GtkWidget *login_box_widget(LoginBox *lb)
{
    if (lb->users->len == 1) {
        gtk_widget_show_all(lb->stack);
        show_auth(lb, g_ptr_array_index(lb->users, 0));
    } else {
        gtk_stack_set_visible_child_name(GTK_STACK(lb->stack), "users");
    }
    return lb->stack;
}

void login_box_show_error(LoginBox *lb, const char *msg) { set_message(lb, msg, TRUE); }
