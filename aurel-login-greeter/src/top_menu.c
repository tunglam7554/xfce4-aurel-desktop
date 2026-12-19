#include <signal.h>
#include "top_menu.h"
#include "config.h"

struct _TopMenu {
    Auth      *auth;
    GtkWidget *box;
    GPtrArray *sessions;
    GPtrArray *session_items;  /* GtkRadioMenuItem*, same order as sessions */
    char      *session_key;
    GPid       osk_pid;
};

/* ---------- helpers ---------- */
static GtkWidget *make_menu_button(const char *icon, const char *tip, GtkWidget *menu)
{
    GtkWidget *btn = gtk_menu_button_new();
    gtk_container_add(GTK_CONTAINER(btn), gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_LARGE_TOOLBAR));
    gtk_button_set_relief(GTK_BUTTON(btn), GTK_RELIEF_NONE);
    gtk_widget_set_tooltip_text(btn, tip);
    gtk_style_context_add_class(gtk_widget_get_style_context(btn), "topbar-button");
    gtk_widget_show_all(menu);
    gtk_widget_set_halign(menu, GTK_ALIGN_END);
    gtk_menu_button_set_popup(GTK_MENU_BUTTON(btn), menu);
    gtk_menu_button_set_direction(GTK_MENU_BUTTON(btn), GTK_ARROW_UP);
    return btn;
}

/* ---------- session ---------- */
static void on_session_toggled(GtkCheckMenuItem *item, gpointer ud)
{
    TopMenu *tm = ud;
    if (!gtk_check_menu_item_get_active(item)) return;
    g_free(tm->session_key);
    tm->session_key = g_strdup(g_object_get_data(G_OBJECT(item), "key"));
}

static GtkWidget *build_session_menu(TopMenu *tm)
{
    GtkWidget *menu = gtk_menu_new();
    GSList *group = NULL;
    tm->session_items = g_ptr_array_new();
    for (guint i = 0; i < tm->sessions->len; i++) {
        SessionInfo *s = g_ptr_array_index(tm->sessions, i);
        GtkWidget *it = gtk_radio_menu_item_new_with_label(group, s->name);
        group = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(it));
        g_object_set_data(G_OBJECT(it), "key", s->key);
        g_signal_connect(it, "toggled", G_CALLBACK(on_session_toggled), tm);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
        g_ptr_array_add(tm->session_items, it);
    }
    return menu;
}

void top_menu_select_session(TopMenu *tm, const char *key)
{
    if (!key) return;
    for (guint i = 0; i < tm->sessions->len; i++) {
        SessionInfo *s = g_ptr_array_index(tm->sessions, i);
        if (g_strcmp0(s->key, key) == 0) {
            gtk_check_menu_item_set_active(g_ptr_array_index(tm->session_items, i), TRUE);
            return;
        }
    }
}

const char *top_menu_get_session(TopMenu *tm) { return tm->session_key; }

/* ---------- language ---------- */
static void on_language_toggled(GtkCheckMenuItem *item, gpointer ud)
{
    TopMenu *tm = ud;
    if (!gtk_check_menu_item_get_active(item)) return;
    GError *e = NULL;
    if (!auth_set_language(tm->auth, g_object_get_data(G_OBJECT(item), "code"), &e)) {
        g_warning("set language: %s", e->message);
        g_error_free(e);
    }
}

static GtkWidget *build_language_menu(TopMenu *tm)
{
    GtkWidget *menu = gtk_menu_new();
    GPtrArray *langs = auth_list_languages(tm->auth);
    const char *cur = auth_current_language(tm->auth);
    GSList *group = NULL;
    for (guint i = 0; i < langs->len; i++) {
        LangInfo *l = g_ptr_array_index(langs, i);
        GtkWidget *it = gtk_radio_menu_item_new_with_label(group, l->name);
        group = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(it));
        g_object_set_data(G_OBJECT(it), "code", l->code);
        if (g_strcmp0(cur, l->code) == 0)
            gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), TRUE);
        g_signal_connect(it, "toggled", G_CALLBACK(on_language_toggled), tm);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
    }
    return menu;
}

/* ---------- accessibility ---------- */
static void on_osk_toggled(GtkCheckMenuItem *item, gpointer ud)
{
    TopMenu *tm = ud;
    if (gtk_check_menu_item_get_active(item)) {
        const char *cmd = g_find_program_in_path("onboard") ? "onboard" : "xvkbd";
        char *argv[] = { (char *)cmd, NULL };
        GError *e = NULL;
        if (!g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, &tm->osk_pid, &e)) {
            g_warning("on-screen keyboard: %s", e->message);
            g_error_free(e);
            gtk_check_menu_item_set_active(item, FALSE);
        }
    } else if (tm->osk_pid) {
        kill(tm->osk_pid, SIGTERM);
        g_spawn_close_pid(tm->osk_pid);
        tm->osk_pid = 0;
    }
}

static void on_contrast_toggled(GtkCheckMenuItem *item, gpointer ud)
{
    (void)ud;
    g_object_set(gtk_settings_get_default(), "gtk-theme-name",
                 gtk_check_menu_item_get_active(item) ? "HighContrast" : NULL, NULL);
}

static void on_large_text_toggled(GtkCheckMenuItem *item, gpointer ud)
{
    (void)ud;
    /* gtk-xft-dpi is DPI * 1024 */
    g_object_set(gtk_settings_get_default(), "gtk-xft-dpi",
                 gtk_check_menu_item_get_active(item) ? 120 * 1024 : 96 * 1024, NULL);
}

static GtkWidget *build_a11y_menu(TopMenu *tm)
{
    GtkWidget *menu = gtk_menu_new();
    struct { const char *label; GCallback cb; } items[] = {
        { _("On-Screen Keyboard"), G_CALLBACK(on_osk_toggled) },
        { _("High Contrast"),      G_CALLBACK(on_contrast_toggled) },
        { _("Large Text"),         G_CALLBACK(on_large_text_toggled) },
    };
    for (guint i = 0; i < G_N_ELEMENTS(items); i++) {
        GtkWidget *it = gtk_check_menu_item_new_with_label(items[i].label);
        g_signal_connect(it, "toggled", items[i].cb, tm);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
    }
    return menu;
}

/* ---------- power ---------- */
static void on_power_activate(GtkMenuItem *item, gpointer ud)
{
    TopMenu *tm = ud;
    GError *e = NULL;
    /* TODO: confirmation dialog for restart / shut down */
    if (!auth_power(tm->auth, GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "act")), &e)) {
        g_warning("power: %s", e->message);
        g_error_free(e);
    }
}

static GtkWidget *build_power_menu(TopMenu *tm)
{
    GtkWidget *menu = gtk_menu_new();
    struct { const char *label; PowerAction act; } items[] = {
        { _("Suspend"),   POWER_SUSPEND },
        { _("Restart"),   POWER_RESTART },
        { _("Shut Down"), POWER_SHUTDOWN },
    };
    for (guint i = 0; i < G_N_ELEMENTS(items); i++) {
        GtkWidget *it = gtk_menu_item_new_with_label(items[i].label);
        g_object_set_data(G_OBJECT(it), "act", GINT_TO_POINTER(items[i].act));
        gtk_widget_set_sensitive(it, auth_can_power(tm->auth, items[i].act));
        g_signal_connect(it, "activate", G_CALLBACK(on_power_activate), tm);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
    }
    return menu;
}

/* ---------- public ---------- */
TopMenu *top_menu_new(Auth *auth)
{
    TopMenu *tm = g_new0(TopMenu, 1);
    tm->auth = auth;
    tm->sessions = auth_list_sessions(auth);

    tm->box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(tm->box), "topbar");

    GtkWidget *sess = make_menu_button("preferences-desktop-display-symbolic", _("Session"), build_session_menu(tm));
    GtkWidget *lang = make_menu_button("preferences-desktop-locale-symbolic", _("Language"), build_language_menu(tm));
    GtkWidget *a11y = make_menu_button("preferences-desktop-accessibility-symbolic", _("Accessibility"), build_a11y_menu(tm));
    GtkWidget *pwr  = make_menu_button("system-shutdown-symbolic", _("Power"), build_power_menu(tm));
    gtk_box_pack_start(GTK_BOX(tm->box), sess, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tm->box), lang, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tm->box), a11y, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tm->box), pwr,  FALSE, FALSE, 0);

    /* default: hint from LightDM, else first session */
    const char *hint = auth_default_session_hint(auth);
    tm->session_key = g_strdup(tm->sessions->len ? ((SessionInfo *)g_ptr_array_index(tm->sessions, 0))->key : "xfce");
    top_menu_select_session(tm, hint);
    return tm;
}

GtkWidget *top_menu_widget(TopMenu *tm) { return tm->box; }
