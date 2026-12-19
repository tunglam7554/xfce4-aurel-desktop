#include <gtk/gtk.h>
#include <string.h>
#include <signal.h>
#include <glib-unix.h>
#include <gdk/gdkx.h>
#include <X11/Xlib.h>
#include <X11/cursorfont.h>
#include "config.h"
#include "auth.h"
#include "login_box.h"
#include "top_menu.h"
#include "status_bar.h"

typedef struct {
    GreeterConfig *cfg;
    Auth          *auth;
    LoginBox      *login;
    TopMenu       *menu;
    gboolean       preview;
} App;

/* ---------- CSS ---------- */
/* The greeter runs as user 'lightdm': it only sees system-wide themes. */
static gboolean in_system_dirs(const char *sub, const char *name, const char *must_have)
{
    const char *const *dirs = g_get_system_data_dirs();
    for (int i = 0; dirs[i]; i++) {
        char *p = g_build_filename(dirs[i], sub, name, must_have, NULL);
        gboolean ok = g_file_test(p, G_FILE_TEST_EXISTS);
        g_free(p);
        if (ok) return TRUE;
    }
    return FALSE;
}

static void check_theme(const char *what, const char *sub, const char *name, const char *must_have)
{
    if (!*name) return;
    if (!in_system_dirs(sub, name, must_have))
        g_warning("%s '%s' is not installed system-wide (/usr/share/%s/%s). "
                  "LightDM runs the greeter as user 'lightdm', which cannot read ~/.themes or ~/.icons. "
                  "Copy it to /usr/share/%s or run: sudo ./install.sh --sync-theme",
                  what, name, sub, name, sub);
}

static void apply_settings(GreeterConfig *cfg)
{
    g_message("config: %s (%s)", cfg->config_path, cfg->config_loaded ? "loaded" : "NOT FOUND - using defaults");

    check_theme("GTK theme", "themes", cfg->gtk_theme, "gtk-3.0");
    check_theme("icon theme", "icons", cfg->icon_theme, "index.theme");
    check_theme("cursor theme", "icons", cfg->cursor_theme, "cursors");

    GtkSettings *st = gtk_settings_get_default();
    if (*cfg->gtk_theme)  g_object_set(st, "gtk-theme-name", cfg->gtk_theme, NULL);
    if (*cfg->icon_theme) g_object_set(st, "gtk-icon-theme-name", cfg->icon_theme, NULL);
    if (*cfg->font)       g_object_set(st, "gtk-font-name", cfg->font, NULL);
    if (*cfg->cursor_theme) g_object_set(st, "gtk-cursor-theme-name", cfg->cursor_theme, NULL);
    if (cfg->cursor_size > 0) g_object_set(st, "gtk-cursor-theme-size", cfg->cursor_size, NULL);

    char *theme, *icons, *font, *cursor;
    g_object_get(st, "gtk-theme-name", &theme, "gtk-icon-theme-name", &icons,
                 "gtk-font-name", &font, "gtk-cursor-theme-name", &cursor, NULL);
    g_message("in use: theme='%s' icons='%s' font='%s' cursor='%s'", theme, icons, font, cursor);
    g_free(theme); g_free(icons); g_free(font); g_free(cursor);
}

/* The greeter runs without a window manager and as user 'lightdm', so nobody sets a
 * cursor: the X root window shows nothing (or an "X"). Set one on the root window and on
 * every toplevel; child windows and menus inherit it. */
static void set_default_cursor(GdkWindow *win)
{
    if (!win) return;
    GdkDisplay *d = gdk_window_get_display(win);
    GdkCursor *c = gdk_cursor_new_from_name(d, "default");
    if (!c) c = gdk_cursor_new_for_display(d, GDK_LEFT_PTR);
    gdk_window_set_cursor(win, c);
    if (c) g_object_unref(c);
}

static void on_toplevel_realize(GtkWidget *w, gpointer ud)
{
    (void)ud;
    set_default_cursor(gtk_widget_get_window(w));
}


/* LightDM can reuse the greeter's X server for the user session. A cursor set on the root
 * window stays there after this process exits, and it is the greeter's cursor theme, not the
 * desktop's - so the desktop then appears to ignore Appearance > Cursor. Put the root window
 * back to a neutral state before the greeter goes away. */
static void reset_root_cursor(void)
{
    GdkDisplay *d = gdk_display_get_default();
    GdkScreen *scr = gdk_screen_get_default();
    if (!d || !scr) return;
    GdkWindow *root = gdk_screen_get_root_window(scr);
    if (root) gdk_window_set_cursor(root, NULL);
    gdk_display_sync(d);
    if (GDK_IS_X11_DISPLAY(d)) {
        /* Hand the root window a plain, theme-independent left_ptr from the X core font, so
         * nothing of the greeter's Xcursor theme is left behind. The desktop (xfsettingsd /
         * xfwm4) replaces it with the user's own cursor theme. */
        Display *xd = GDK_DISPLAY_XDISPLAY(d);
        Cursor c = XCreateFontCursor(xd, XC_left_ptr);
        XDefineCursor(xd, GDK_WINDOW_XID(root), c);
        XFreeCursor(xd, c);
        XFlush(xd);
    }
}

static gboolean on_term_signal(gpointer ud)
{
    (void)ud;
    gtk_main_quit();
    return G_SOURCE_REMOVE;
}

static void load_css(App *app)
{
    GdkScreen *screen = gdk_screen_get_default();

    GtkCssProvider *base = gtk_css_provider_new();
    char *path = g_build_filename(app->cfg->datadir, "greeter.css", NULL);
    GError *e = NULL;
    if (!gtk_css_provider_load_from_path(base, path, &e)) {
        g_warning("CSS %s: %s", path, e->message);
        g_error_free(e);
    }
    gtk_style_context_add_provider_for_screen(screen, GTK_STYLE_PROVIDER(base),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_free(path);

    /* Wallpaper: shown as-is. Blur (if any) is baked into the image by the settings app. */
    char *css;
    const char *bg = app->cfg->background;
    if (bg && *bg && g_file_test(bg, G_FILE_TEST_EXISTS)) {
        char *uri = g_filename_to_uri(bg, NULL, NULL);
        css = g_strdup_printf(".greeter-bg { background-image: url('%s'); "
                              "background-size: cover; background-position: center; }", uri);
        g_free(uri);
    } else {
        css = g_strdup(".greeter-bg { background-image: linear-gradient(160deg, #1d4f91, #0a1d3a); }");
    }
    GtkCssProvider *bgp = gtk_css_provider_new();
    gtk_css_provider_load_from_data(bgp, css, -1, NULL);
    gtk_style_context_add_provider_for_screen(screen, GTK_STYLE_PROVIDER(bgp),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    g_free(css);
}

/* ---------- callbacks ---------- */
static void on_user_selected(const UserInfo *u, gpointer ud)
{
    App *app = ud;
    if (u->session && *u->session) top_menu_select_session(app->menu, u->session);
}

static void on_authenticated(const UserInfo *u, gpointer ud)
{
    (void)u;
    App *app = ud;
    GError *e = NULL;
    const char *session = top_menu_get_session(app->menu);
    if (!auth_start_session(app->auth, session, &e)) {
        login_box_show_error(app->login, e->message);
        g_error_free(e);
        return;
    }
    if (app->preview) gtk_main_quit();
}

/* ---------- windows ---------- */
static GtkWidget *new_fullscreen_window(App *app, GdkMonitor *mon)
{
    GtkWidget *w = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_decorated(GTK_WINDOW(w), app->preview);
    g_signal_connect(w, "realize", G_CALLBACK(on_toplevel_realize), NULL);
    if (app->preview) {
        gtk_window_set_default_size(GTK_WINDOW(w), 1280, 720);
    } else {
        GdkRectangle r;
        gdk_monitor_get_geometry(mon, &r);
        gtk_window_move(GTK_WINDOW(w), r.x, r.y);
        gtk_window_set_default_size(GTK_WINDOW(w), r.width, r.height);
    }
    return w;
}

static GtkWidget *background_widget(void)
{
    GtkWidget *bg = gtk_event_box_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(bg), "greeter-bg");
    return bg;
}

static void build_main_window(App *app, GdkMonitor *mon)
{
    GtkWidget *win = new_fullscreen_window(app, mon);
    GtkWidget *overlay = gtk_overlay_new();
    gtk_container_add(GTK_CONTAINER(win), overlay);
    gtk_container_add(GTK_CONTAINER(overlay), background_widget());

    /* bottom-right: session / language / accessibility / power */
    app->menu = top_menu_new(app->auth);
    GtkWidget *top = top_menu_widget(app->menu);
    gtk_widget_set_halign(top, GTK_ALIGN_END);
    gtk_widget_set_valign(top, GTK_ALIGN_END);
    gtk_widget_set_margin_bottom(top, 8);
    gtk_widget_set_margin_end(top, 12);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), top);

    /* centre: avatar + name + password (or user picker) */
    GPtrArray *users = auth_list_users(app->auth);
    LoginBoxCallbacks cb = { on_user_selected, on_authenticated, app };
    app->login = login_box_new(app->cfg, app->auth, users, &cb);
    GtkWidget *center = login_box_widget(app->login);
    gtk_widget_set_halign(center, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(center, GTK_ALIGN_CENTER);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), center);

    /* top-right: status icons + clock, aligned with the desktop panel */
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), status_bar_new(app->cfg));

    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    gtk_widget_show_all(win);
}

static void build_extra_window(App *app, GdkMonitor *mon)
{
    GtkWidget *win = new_fullscreen_window(app, mon);
    gtk_container_add(GTK_CONTAINER(win), background_widget());
    gtk_widget_show_all(win);
}

int main(int argc, char **argv)
{
    App app = {0};
    for (int i = 1; i < argc; i++)
        if (strcmp(argv[i], "--preview") == 0) app.preview = TRUE;

    gtk_init(&argc, &argv);
    app.cfg = config_load();

    /* Apply GTK settings before initializing LightDM. The live greeter backend
     * can touch GTK state during setup; set the theme and icon theme first so
     * those settings are in place before any GTK resources are initialized. */
    apply_settings(app.cfg);

    GError *err = NULL;
    app.auth = auth_new(app.preview, &err);
    if (!app.auth) {
        g_printerr("Cannot connect to LightDM: %s\n(run with --preview to test outside LightDM)\n", err->message);
        return 1;
    }

    set_default_cursor(gdk_screen_get_root_window(gdk_screen_get_default()));
    load_css(&app);

    GdkDisplay *disp = gdk_display_get_default();
    GdkMonitor *primary = gdk_display_get_primary_monitor(disp);
    if (!primary) primary = gdk_display_get_monitor(disp, 0);

    build_main_window(&app, primary);
    if (!app.preview)
        for (int i = 0; i < gdk_display_get_n_monitors(disp); i++) {
            GdkMonitor *m = gdk_display_get_monitor(disp, i);
            if (m != primary) build_extra_window(&app, m);
        }

    g_unix_signal_add(SIGTERM, on_term_signal, NULL);
    g_unix_signal_add(SIGINT,  on_term_signal, NULL);

    gtk_main();
    reset_root_cursor();
    return 0;
}
