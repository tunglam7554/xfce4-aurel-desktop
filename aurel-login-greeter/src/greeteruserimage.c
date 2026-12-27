/*
 * Copyright (C) 2010 - 2011, Robert Ancell <robert.ancell@canonical.com>
 * Copyright (C) 2011, Gunnar Hjalmarsson <ubuntu@gunnar.cc>
 * Copyright (C) 2012 - 2013, Lionel Le Folgoc <mrpouit@ubuntu.com>
 * Copyright (C) 2012, Julien Lavergne <gilir@ubuntu.com>
 * Copyright (C) 2013 - 2015, Simon Steinbeiß <ochosi@shimmerproject.org>
 * Copyright (C) 2013 - 2024, Sean Davis <sean@bluesabre.org>
 * Copyright (C) 2014, Andrew P. <pan.pav.7c5@gmail.com>
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See http://www.gnu.org/copyleft/gpl.html the full text of the
 * license.
 */

#include <lightdm.h>

#include "greeterconfiguration.h"
#include "greeteruserimage.h"


#define VALUE_IS_ICON_PATH(v) (v[0] == '/')
#define VALUE_ICON_PATH(v) (v)

#define VALUE_IS_ICON_NAME(v) (v[0] == '#')
#define VALUE_ICON_NAME(v) (v + 1)


static GdkPixbuf *
round_image (GdkPixbuf *pixbuf)
{
    GdkPixbuf *dest = NULL;
    cairo_surface_t *surface;
    cairo_t *cr;
    gint size;

    size = gdk_pixbuf_get_width (pixbuf);
    surface = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, size, size);
    cr = cairo_create (surface);

    /* Clip a circle */
    cairo_arc (cr, size/2, size/2, size/2, 0, 2 * G_PI);
    cairo_clip (cr);
    cairo_new_path (cr);

    gdk_cairo_set_source_pixbuf (cr, pixbuf, 0, 0);
    cairo_paint (cr);

    dest = gdk_pixbuf_get_from_surface (surface, 0, 0, size, size);
    cairo_surface_destroy (surface);
    cairo_destroy (cr);

    return dest;
}

static GdkPixbuf *
get_default_user_image_from_settings (gint size)
{
    GdkPixbuf *image = NULL;
    gchar *value = NULL;
    GError *error = NULL;

    value = config_get_string (NULL, CONFIG_KEY_DEFAULT_USER_IMAGE, NULL);
    if (!value)
        return NULL;

    if (VALUE_IS_ICON_PATH(value))
    {
        image = gdk_pixbuf_new_from_file_at_scale (VALUE_ICON_PATH(value),
                                                   size,
                                                   size,
                                                   FALSE,
                                                   &error);

        if (!image)
        {
            g_warning ("Failed to load default user image from path: %s", error->message);
            g_clear_error (&error);
        }
    }
    else if (VALUE_IS_ICON_NAME(value))
    {
        image = gtk_icon_theme_load_icon (gtk_icon_theme_get_default (),
                                          VALUE_ICON_NAME(value),
                                          size,
                                          GTK_ICON_LOOKUP_FORCE_SIZE,
                                          &error);

        if (!image)
        {
            g_warning ("Failed to load default user image from icon theme: %s", error->message);
            g_clear_error (&error);
        }
    }

    g_free (value);

    return image;
}

/* Scale to cover a size x size square and crop the centre, so that
 * non-square pictures keep their proportions */
static GdkPixbuf *
load_cropped (const gchar *path, gint size, GError **error)
{
    GdkPixbuf *scaled, *cropped;
    gint width = 0, height = 0;

    gdk_pixbuf_get_file_info (path, &width, &height);
    scaled = gdk_pixbuf_new_from_file_at_scale (path,
                                                width > height ? -1 : size,
                                                width > height ? size : -1,
                                                TRUE, error);
    if (!scaled)
        return NULL;

    cropped = gdk_pixbuf_new_subpixbuf (scaled,
                                        MAX (0, gdk_pixbuf_get_width (scaled) - size) / 2,
                                        MAX (0, gdk_pixbuf_get_height (scaled) - size) / 2,
                                        MIN (size, gdk_pixbuf_get_width (scaled)),
                                        MIN (size, gdk_pixbuf_get_height (scaled)));
    g_object_unref (scaled);
    return cropped;
}

/* Translucent dark disc with a white person symbol */
static GdkPixbuf *
draw_fallback_image (gint size)
{
    static const GdkRGBA white = { 1.0, 1.0, 1.0, 0.9 };
    cairo_surface_t *surface = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, size, size);
    cairo_t *cr = cairo_create (surface);
    GtkIconInfo *info;
    GdkPixbuf *result;

    cairo_arc (cr, size / 2.0, size / 2.0, size / 2.0, 0, 2 * G_PI);
    cairo_set_source_rgba (cr, 0, 0, 0, 0.45);
    cairo_fill (cr);

    info = gtk_icon_theme_lookup_icon (gtk_icon_theme_get_default (), "avatar-default-symbolic",
                                       size / 2, GTK_ICON_LOOKUP_FORCE_SIZE);
    if (info)
    {
        GdkPixbuf *icon = gtk_icon_info_load_symbolic (info, &white, NULL, NULL, NULL, NULL, NULL);
        if (icon)
        {
            gdk_cairo_set_source_pixbuf (cr, icon, size / 4, size / 4);
            cairo_paint (cr);
            g_object_unref (icon);
        }
        g_object_unref (info);
    }

    result = gdk_pixbuf_get_from_surface (surface, 0, 0, size, size);
    cairo_destroy (cr);
    cairo_surface_destroy (surface);
    return result;
}

static GdkPixbuf *
greeter_get_user_image (const gchar *username, gint size)
{
    LightDMUser *user = NULL;
    GdkPixbuf *temp_image = NULL, *image = NULL;
    GError *error = NULL;
    gboolean fallback = FALSE;
    const gchar *path;

    if (username)
        user = lightdm_user_list_get_user_by_name (lightdm_user_list_get_instance (), username);

    if (user)
    {
        path = lightdm_user_get_image (user);
        if (path)
        {
            image = load_cropped (path, size, &error);
            if (!image)
            {
                g_debug ("Failed to load user image: %s", error->message);
                g_clear_error (&error);
            }
        }
    }

    /* A default picture set in the configuration wins over the drawn one */
    if (!image)
        image = get_default_user_image_from_settings (size);
    if (!image)
    {
        image = draw_fallback_image (size);
        fallback = TRUE;
    }

    if (image && !fallback && config_get_bool (NULL, CONFIG_KEY_ROUND_USER_IMAGE, TRUE))
    {
        temp_image = round_image (image);
        if (temp_image != NULL)
        {
            g_object_unref (image);
            image = temp_image;
        }
    }

    return image;
}

void
greeter_set_user_image (GtkImage *image, const gchar *username, gint size)
{
    gint scale = gtk_widget_get_scale_factor (GTK_WIDGET (image));
    GdkPixbuf *pixbuf = greeter_get_user_image (username, size * scale);
    cairo_surface_t *surface;

    if (!pixbuf)
        return;

    surface = gdk_cairo_surface_create_from_pixbuf (pixbuf, scale, NULL);
    gtk_image_set_from_surface (image, surface);
    cairo_surface_destroy (surface);
    g_object_unref (pixbuf);
}
