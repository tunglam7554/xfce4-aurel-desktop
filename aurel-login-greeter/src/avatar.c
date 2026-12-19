#include "avatar.h"
#include <math.h>

typedef struct {
    GdkPixbuf *pb;   /* already scaled to cover size x size */
    char      *initial;
    int        size;
} AvatarData;

static void avatar_data_free(AvatarData *a)
{
    g_clear_object(&a->pb);
    g_free(a->initial);
    g_free(a);
}

static gboolean avatar_draw(GtkWidget *w, cairo_t *cr, gpointer ud)
{
    (void)w;
    AvatarData *a = ud;
    double r = a->size / 2.0;

    cairo_save(cr);
    cairo_arc(cr, r, r, r - 2, 0, 2 * G_PI);
    cairo_clip(cr);
    if (a->pb) {
        int pw = gdk_pixbuf_get_width(a->pb), ph = gdk_pixbuf_get_height(a->pb);
        gdk_cairo_set_source_pixbuf(cr, a->pb, -(pw - a->size) / 2.0, -(ph - a->size) / 2.0);
        cairo_paint(cr);
    } else {
        cairo_set_source_rgba(cr, 1, 1, 1, 0.2);
        cairo_paint(cr);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.9);
        cairo_select_font_face(cr, "sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, a->size * 0.45);
        cairo_text_extents_t ext;
        cairo_text_extents(cr, a->initial, &ext);
        cairo_move_to(cr, r - ext.width / 2 - ext.x_bearing, r - ext.height / 2 - ext.y_bearing);
        cairo_show_text(cr, a->initial);
    }
    cairo_restore(cr);

    cairo_new_path(cr);
    cairo_arc(cr, r, r, r - 1, 0, 2 * G_PI);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.35);
    cairo_set_line_width(cr, 2);
    cairo_stroke(cr);
    return FALSE;
}

GtkWidget *avatar_new(const char *image_path, const char *label, int size)
{
    AvatarData *a = g_new0(AvatarData, 1);
    a->size = size;

    if (image_path && *image_path) {
        GdkPixbuf *src = gdk_pixbuf_new_from_file(image_path, NULL);
        if (src) {
            int w = gdk_pixbuf_get_width(src), h = gdk_pixbuf_get_height(src);
            double s = MAX((double)size / w, (double)size / h);
            a->pb = gdk_pixbuf_scale_simple(src, (int)ceil(w * s), (int)ceil(h * s), GDK_INTERP_BILINEAR);
            g_object_unref(src);
        }
    }
    if (!a->pb) {
        gunichar ch = (label && *label) ? g_utf8_get_char(label) : '?';
        char buf[8] = {0};
        g_unichar_to_utf8(g_unichar_toupper(ch), buf);
        a->initial = g_strdup(buf);
    }

    GtkWidget *da = gtk_drawing_area_new();
    gtk_widget_set_size_request(da, size, size);
    gtk_widget_set_halign(da, GTK_ALIGN_CENTER);
    g_signal_connect(da, "draw", G_CALLBACK(avatar_draw), a);
    g_signal_connect_swapped(da, "destroy", G_CALLBACK(avatar_data_free), a);
    return da;
}
