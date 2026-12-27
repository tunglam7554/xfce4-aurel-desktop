/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <glib/gi18n.h>

#include "greeterconfiguration.h"
#include "greeterloginscreen.h"
#include "greeteruserimage.h"

#define TILE_IMAGE_SIZE 96
#define TILES_PER_LINE 5

static const gchar *TILE_DATA_USERNAME = "username";

static GtkStack *stack;
static GtkBox *user_list;
static GtkTreeModel *model;
static GtkComboBox *user_combo;
static GtkLabel *display_name_label;
static GtkEntry *password_entry;
static GtkToggleButton *reveal_button;
static GtkWidget *login_button;

static gchar *last_username;
static guint rebuild_id;
static gboolean prompt_secret = TRUE;

static gboolean
find_user (const gchar *username, GtkTreeIter *iter)
{
    gboolean valid = gtk_tree_model_get_iter_first (model, iter);

    while (valid)
    {
        gchar *name = NULL;
        gboolean found;

        gtk_tree_model_get (model, iter, 0, &name, -1);
        found = g_strcmp0 (name, username) == 0;
        g_free (name);
        if (found)
            return TRUE;
        valid = gtk_tree_model_iter_next (model, iter);
    }
    return FALSE;
}

/* The hidden combo box stays the single source of truth for the selection,
 * so choosing a tile runs the greeter's existing "changed" handler */
static void
tile_clicked_cb (GtkButton *button, gpointer user_data)
{
    GtkTreeIter iter;

    if (find_user (g_object_get_data (G_OBJECT (button), TILE_DATA_USERNAME), &iter))
        gtk_combo_box_set_active_iter (user_combo, &iter);
}

static GtkWidget *
create_tile (const gchar *username, const gchar *display_name)
{
    GtkWidget *button = gtk_button_new ();
    GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 10);
    GtkWidget *label = gtk_label_new (display_name);

    if (!config_get_bool (NULL, CONFIG_KEY_HIDE_USER_IMAGE, FALSE))
    {
        GtkWidget *image = gtk_image_new ();
        greeter_set_user_image (GTK_IMAGE (image), username, TILE_IMAGE_SIZE);
        gtk_container_add (GTK_CONTAINER (box), image);
    }

    gtk_label_set_ellipsize (GTK_LABEL (label), PANGO_ELLIPSIZE_END);
    gtk_label_set_width_chars (GTK_LABEL (label), 14);
    gtk_label_set_max_width_chars (GTK_LABEL (label), 14);
    gtk_container_add (GTK_CONTAINER (box), label);
    gtk_container_add (GTK_CONTAINER (button), box);

    gtk_style_context_add_class (gtk_widget_get_style_context (button), "user-tile");
    gtk_widget_set_tooltip_text (button, display_name);
    g_object_set_data_full (G_OBJECT (button), TILE_DATA_USERNAME, g_strdup (username), g_free);
    g_signal_connect (button, "clicked", G_CALLBACK (tile_clicked_cb), NULL);
    gtk_widget_show_all (button);
    return button;
}

/* Rows of up to TILES_PER_LINE tiles, each centred, the last one included */
static void
rebuild_tiles (void)
{
    GtkTreeIter iter;
    gboolean valid;
    GtkWidget *row = NULL;
    gint count = 0;
    GList *rows = gtk_container_get_children (GTK_CONTAINER (user_list));

    g_list_free_full (rows, (GDestroyNotify) gtk_widget_destroy);

    for (valid = gtk_tree_model_get_iter_first (model, &iter); valid;
         valid = gtk_tree_model_iter_next (model, &iter))
    {
        gchar *name = NULL, *display_name = NULL;

        gtk_tree_model_get (model, &iter, 0, &name, 1, &display_name, -1);
        /* A row appended but not yet filled has no name */
        if (name)
        {
            if (count++ % TILES_PER_LINE == 0)
            {
                row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 16);
                gtk_widget_set_halign (row, GTK_ALIGN_CENTER);
                gtk_widget_show (row);
                gtk_container_add (GTK_CONTAINER (user_list), row);
            }
            gtk_container_add (GTK_CONTAINER (row), create_tile (name, display_name));
        }
        g_free (name);
        g_free (display_name);
    }
}

static gboolean
rebuild_idle_cb (gpointer user_data)
{
    rebuild_id = 0;
    rebuild_tiles ();
    return G_SOURCE_REMOVE;
}

static void
queue_rebuild (void)
{
    if (!rebuild_id)
        rebuild_id = g_idle_add (rebuild_idle_cb, NULL);
}

void
greeter_login_screen_show_users (const gchar *username)
{
    GList *rows, *row, *children, *item;
    GtkWidget *focus = NULL;

    if (rebuild_id)
    {
        g_source_remove (rebuild_id);
        rebuild_idle_cb (NULL);
    }
    if (username)
    {
        g_free (last_username);
        last_username = g_strdup (username);
    }

    gtk_stack_set_visible_child_name (stack, "users");

    rows = gtk_container_get_children (GTK_CONTAINER (user_list));
    for (row = rows; row; row = row->next)
    {
        children = gtk_container_get_children (GTK_CONTAINER (row->data));
        for (item = children; item; item = item->next)
        {
            gboolean match = g_strcmp0 (g_object_get_data (G_OBJECT (item->data), TILE_DATA_USERNAME),
                                        last_username) == 0;
            if (!focus || match)
                focus = item->data;
        }
        g_list_free (children);
    }
    g_list_free (rows);

    if (focus)
        gtk_widget_grab_focus (focus);
}

void
greeter_login_screen_show_login (const gchar *username)
{
    GtkTreeIter iter;
    gchar *display_name = NULL;

    g_free (last_username);
    last_username = g_strdup (username);

    if (find_user (username, &iter))
        gtk_tree_model_get (model, &iter, 1, &display_name, -1);
    gtk_label_set_text (display_name_label, display_name ? display_name : _("Other..."));
    g_free (display_name);

    gtk_entry_set_text (password_entry, "");
    greeter_login_screen_set_prompt_secret (TRUE);
    gtk_widget_show (GTK_WIDGET (password_entry));
    gtk_stack_set_visible_child_name (stack, "login");
}

static void
update_reveal_button (void)
{
    gboolean active = gtk_toggle_button_get_active (reveal_button);
    const gchar *text = active ? _("Hide password") : _("Show password");

    gtk_image_set_from_icon_name (GTK_IMAGE (gtk_bin_get_child (GTK_BIN (reveal_button))),
                                  active ? "view-conceal-symbolic" : "view-reveal-symbolic",
                                  GTK_ICON_SIZE_MENU);
    gtk_widget_set_tooltip_text (GTK_WIDGET (reveal_button), text);
    atk_object_set_name (gtk_widget_get_accessible (GTK_WIDGET (reveal_button)), text);
}

static void
reveal_toggled_cb (GtkToggleButton *button, gpointer user_data)
{
    gtk_entry_set_visibility (password_entry, gtk_toggle_button_get_active (button));
    update_reveal_button ();
}

/* The greeter hides the entry for guests and password-less accounts; offer
 * the "Log In" button in its place */
static void
sync_password_widgets (void)
{
    gboolean visible = gtk_widget_get_visible (GTK_WIDGET (password_entry));

    gtk_widget_set_visible (GTK_WIDGET (reveal_button), visible && prompt_secret);
    gtk_widget_set_visible (login_button, !visible);
}

void
greeter_login_screen_set_prompt_secret (gboolean secret)
{
    prompt_secret = secret;
    gtk_toggle_button_set_active (reveal_button, FALSE);
    gtk_entry_set_visibility (password_entry, !secret);
    sync_password_widgets ();
}

void
greeter_login_screen_init (GtkBuilder *builder)
{
    GList *chain;

    stack = GTK_STACK (gtk_builder_get_object (builder, "login_stack"));
    user_list = GTK_BOX (gtk_builder_get_object (builder, "user_list"));
    model = GTK_TREE_MODEL (gtk_builder_get_object (builder, "user_liststore"));
    user_combo = GTK_COMBO_BOX (gtk_builder_get_object (builder, "user_combobox"));
    display_name_label = GTK_LABEL (gtk_builder_get_object (builder, "display_name_label"));
    password_entry = GTK_ENTRY (gtk_builder_get_object (builder, "password_entry"));
    reveal_button = GTK_TOGGLE_BUTTON (gtk_builder_get_object (builder, "reveal_button"));
    login_button = GTK_WIDGET (gtk_builder_get_object (builder, "login_button"));

    g_signal_connect (model, "row-inserted", G_CALLBACK (queue_rebuild), NULL);
    g_signal_connect (model, "row-changed", G_CALLBACK (queue_rebuild), NULL);
    g_signal_connect (model, "row-deleted", G_CALLBACK (queue_rebuild), NULL);
    g_signal_connect (reveal_button, "toggled", G_CALLBACK (reveal_toggled_cb), NULL);
    g_signal_connect (password_entry, "notify::visible", G_CALLBACK (sync_password_widgets), NULL);

    /* GtkOverlay sorts its overlay child ahead of the entry; state the order */
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    chain = g_list_append (g_list_append (NULL, password_entry), reveal_button);
    gtk_container_set_focus_chain (GTK_CONTAINER (gtk_builder_get_object (builder, "password_overlay")), chain);
    g_list_free (chain);
    G_GNUC_END_IGNORE_DEPRECATIONS

    update_reveal_button ();
    sync_password_widgets ();
}
