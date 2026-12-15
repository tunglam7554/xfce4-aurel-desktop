#include "ui/media.h"

#define MPRIS_PREFIX      "org.mpris.MediaPlayer2."
#define MPRIS_PATH        "/org/mpris/MediaPlayer2"
#define MPRIS_PLAYER      "org.mpris.MediaPlayer2.Player"
#define DBUS_NAME         "org.freedesktop.DBus"
#define DBUS_PATH         "/org/freedesktop/DBus"
#define DBUS_INTERFACE    "org.freedesktop.DBus"
#define PROPERTIES_IFACE  "org.freedesktop.DBus.Properties"
#define COVER_SIZE        92
#define COVER_RADIUS      12

typedef struct {
  guint             refs;
  gboolean          disposed;
  GDBusConnection  *connection;
  GCancellable     *cancel;
  gchar            *player;
  gchar            *playback_status;
  gchar            *art_url;
  gchar            *fallback_player;
  GPtrArray        *players;
  guint             bus_signal_id;
  guint             player_signal_id;
  guint             seeked_signal_id;
  guint             refresh_timeout;
  guint             position_timeout;
  guint             probe_index;
  guint             probe_generation;
  guint             player_generation;
  guint             art_generation;
  gboolean          can_control;
  gboolean          can_go_previous;
  gboolean          can_go_next;
  gboolean          can_play;
  gboolean          can_pause;
  gint64            position_us;
  gint64            duration_us;
  gint64            position_updated_at;
  GtkWidget        *cover;
  GtkWidget        *title;
  GtkWidget        *artist;
  GtkWidget        *elapsed_label;
  GtkWidget        *duration_label;
  GtkWidget        *progress;
  GtkWidget        *previous;
  GtkWidget        *play_pause;
  GtkWidget        *next;
} CcMedia;

typedef struct {
  CcMedia *media;
  gchar   *player;
  guint    generation;
} PlayerRequest;

typedef struct {
  CcMedia *media;
  guint    generation;
} ArtRequest;

static CcMedia *
media_ref (CcMedia *media)
{
  media->refs++;
  return media;
}

static void
media_unref (CcMedia *media)
{
  if (--media->refs != 0)
    return;

  g_clear_object (&media->connection);
  g_clear_object (&media->cancel);
  g_ptr_array_unref (media->players);
  g_free (media->player);
  g_free (media->playback_status);
  g_free (media->art_url);
  g_free (media->fallback_player);
  g_free (media);
}

static void
player_request_free (PlayerRequest *request)
{
  media_unref (request->media);
  g_free (request->player);
  g_free (request);
}

static gchar *
format_time (gint64 time_us)
{
  guint64 seconds = (guint64) MAX (time_us, 0) / G_USEC_PER_SEC;
  guint64 hours = seconds / 3600;
  guint64 minutes = (seconds / 60) % 60;
  guint64 remainder = seconds % 60;

  if (hours > 0)
    return g_strdup_printf ("%" G_GUINT64_FORMAT ":%02" G_GUINT64_FORMAT
                            ":%02" G_GUINT64_FORMAT, hours, minutes, remainder);
  return g_strdup_printf ("%02" G_GUINT64_FORMAT ":%02" G_GUINT64_FORMAT,
                          minutes, remainder);
}

static void
media_update_time (CcMedia *media)
{
  gint64 position = media->position_us;
  gchar *elapsed, *duration;

  if (g_strcmp0 (media->playback_status, "Playing") == 0 &&
      media->position_updated_at > 0)
    position += MAX ((gint64) 0,
                     g_get_monotonic_time () - media->position_updated_at);
  if (media->duration_us > 0)
    position = MIN (position, media->duration_us);

  gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR (media->progress),
      media->duration_us > 0 ? (gdouble) position / media->duration_us : 0.0);

  elapsed = format_time (position);
  duration = media->duration_us > 0 ? format_time (media->duration_us)
                                    : g_strdup ("--:--");
  gtk_label_set_text (GTK_LABEL (media->elapsed_label), elapsed);
  gtk_label_set_text (GTK_LABEL (media->duration_label), duration);
  g_free (elapsed);
  g_free (duration);
}

static gboolean
media_position_tick (gpointer user_data)
{
  CcMedia *media = user_data;

  if (media->disposed ||
      g_strcmp0 (media->playback_status, "Playing") != 0)
    {
      media->position_timeout = 0;
      return G_SOURCE_REMOVE;
    }

  media_update_time (media);
  return G_SOURCE_CONTINUE;
}

static void
media_update_position_timer (CcMedia *media)
{
  if (g_strcmp0 (media->playback_status, "Playing") == 0)
    {
      if (media->position_timeout == 0)
        media->position_timeout = g_timeout_add_seconds (1, media_position_tick,
                                                          media);
    }
  else if (media->position_timeout)
    {
      g_source_remove (media->position_timeout);
      media->position_timeout = 0;
    }
}

static void
art_request_free (ArtRequest *request)
{
  media_unref (request->media);
  g_free (request);
}

static GdkPixbuf *
round_artwork_corners (GdkPixbuf *pixbuf)
{
  GdkPixbuf *rounded;
  guchar *pixels;
  gint width, height, channels, stride;

  rounded = gdk_pixbuf_add_alpha (pixbuf, FALSE, 0, 0, 0);
  width = gdk_pixbuf_get_width (rounded);
  height = gdk_pixbuf_get_height (rounded);
  channels = gdk_pixbuf_get_n_channels (rounded);
  stride = gdk_pixbuf_get_rowstride (rounded);
  pixels = gdk_pixbuf_get_pixels (rounded);

  for (gint y = 0; y < height; y++)
    for (gint x = 0; x < width; x++)
      {
        gint cx = x < COVER_RADIUS ? COVER_RADIUS - 1 - x
                 : x >= width - COVER_RADIUS ? x - (width - COVER_RADIUS) : -1;
        gint cy = y < COVER_RADIUS ? COVER_RADIUS - 1 - y
                 : y >= height - COVER_RADIUS ? y - (height - COVER_RADIUS) : -1;

        if (cx >= 0 && cy >= 0 && cx * cx + cy * cy >= COVER_RADIUS * COVER_RADIUS)
          pixels[y * stride + x * channels + 3] = 0;
      }

  return rounded;
}

static void
media_update_buttons (CcMedia *media)
{
  gboolean playing = g_strcmp0 (media->playback_status, "Playing") == 0;
  GtkWidget *image = gtk_button_get_image (GTK_BUTTON (media->play_pause));

  gtk_image_set_from_icon_name (GTK_IMAGE (image),
                                playing ? "media-playback-pause-symbolic"
                                        : "media-playback-start-symbolic",
                                GTK_ICON_SIZE_BUTTON);
  gtk_widget_set_sensitive (media->previous,
                            media->can_control && media->can_go_previous);
  gtk_widget_set_sensitive (media->next,
                            media->can_control && media->can_go_next);
  gtk_widget_set_sensitive (media->play_pause,
                            media->can_control &&
                            (playing ? media->can_pause : media->can_play));
}

static void
media_set_idle (CcMedia    *media,
                const gchar *title,
                const gchar *subtitle)
{
  media->can_control = FALSE;
  media->can_go_previous = FALSE;
  media->can_go_next = FALSE;
  media->can_play = FALSE;
  media->can_pause = FALSE;
  media->position_us = 0;
  media->duration_us = 0;
  media->position_updated_at = 0;
  g_clear_pointer (&media->playback_status, g_free);
  g_clear_pointer (&media->art_url, g_free);
  media->art_generation++;
  gtk_label_set_text (GTK_LABEL (media->title), title);
  gtk_label_set_text (GTK_LABEL (media->artist), subtitle);
  gtk_image_set_from_icon_name (GTK_IMAGE (media->cover),
                                "audio-x-generic-symbolic",
                                GTK_ICON_SIZE_BUTTON);
  gtk_image_set_pixel_size (GTK_IMAGE (media->cover), 28);
  gtk_widget_set_tooltip_text (media->cover, NULL);
  media_update_position_timer (media);
  media_update_time (media);
  media_update_buttons (media);
}

static gchar *
variant_string (GVariant   *dictionary,
                const gchar *key)
{
  GVariant *value = g_variant_lookup_value (dictionary, key,
                                            G_VARIANT_TYPE_STRING);
  gchar *result = value ? g_variant_dup_string (value, NULL) : NULL;
  g_clear_pointer (&value, g_variant_unref);
  return result;
}

static gchar *
variant_string_array (GVariant   *dictionary,
                      const gchar *key)
{
  GVariant *value = g_variant_lookup_value (dictionary, key,
                                            G_VARIANT_TYPE_STRING_ARRAY);
  gchar *result = NULL;

  if (value)
    {
      gchar **items = g_variant_dup_strv (value, NULL);
      if (items[0] != NULL)
        result = g_strjoinv (", ", items);
      g_strfreev (items);
      g_variant_unref (value);
    }

  return result;
}

static void
loader_size_prepared (GdkPixbufLoader *loader,
                      gint             width,
                      gint             height,
                      gpointer         user_data)
{
  gdouble scale;

  if (width == height && width == COVER_SIZE)
    return;
  /* Scale to cover the square; the excess is center-cropped after decoding. */
  scale = MAX ((gdouble) COVER_SIZE / width,
               (gdouble) COVER_SIZE / height);
  gdk_pixbuf_loader_set_size (loader, MAX (1, (gint) (width * scale)),
                              MAX (1, (gint) (height * scale)));
}

static void
art_loaded (GObject      *source,
            GAsyncResult *result,
            gpointer      user_data)
{
  ArtRequest *request = user_data;
  CcMedia *media = request->media;
  GError *error = NULL;
  gchar *contents = NULL;
  gsize length = 0;
  GdkPixbufLoader *loader = NULL;
  GdkPixbuf *pixbuf = NULL;

  if (!g_file_load_contents_finish (G_FILE (source), result, &contents,
                                    &length, NULL, &error))
    {
      if (!media->disposed && request->generation == media->art_generation)
        gtk_widget_set_tooltip_text (media->cover,
                                     error ? error->message :
                                             "Album artwork is unavailable");
      g_clear_error (&error);
      goto out;
    }

  loader = gdk_pixbuf_loader_new ();
  g_signal_connect (loader, "size-prepared",
                    G_CALLBACK (loader_size_prepared), NULL);
  if (gdk_pixbuf_loader_write (loader, (const guchar *) contents, length,
                               &error) &&
      gdk_pixbuf_loader_close (loader, &error))
    {
      GdkPixbuf *loaded = gdk_pixbuf_loader_get_pixbuf (loader);
      if (loaded)
        {
          gint width = gdk_pixbuf_get_width (loaded);
          gint height = gdk_pixbuf_get_height (loaded);
          gint side = MIN (width, height);
          gint x = (width - side) / 2;
          gint y = (height - side) / 2;
          GdkPixbuf *square = gdk_pixbuf_new_subpixbuf (loaded, x, y,
                                                       side, side);
          if (side != COVER_SIZE)
            {
              pixbuf = gdk_pixbuf_scale_simple (square, COVER_SIZE, COVER_SIZE,
                                                GDK_INTERP_BILINEAR);
              g_object_unref (square);
            }
          else
            pixbuf = square;
          if (pixbuf)
            {
              GdkPixbuf *rounded = round_artwork_corners (pixbuf);
              g_object_unref (pixbuf);
              pixbuf = rounded;
            }
        }
    }

  if (pixbuf && !media->disposed &&
      request->generation == media->art_generation)
    {
      gtk_image_set_from_pixbuf (GTK_IMAGE (media->cover), pixbuf);
      gtk_widget_set_tooltip_text (media->cover, "Album artwork");
    }
  else if (error && !media->disposed &&
           request->generation == media->art_generation)
    gtk_widget_set_tooltip_text (media->cover, error->message);

  g_clear_object (&pixbuf);
  g_clear_object (&loader);
  g_clear_error (&error);
  g_free (contents);

out:
  art_request_free (request);
}

static void
media_load_artwork (CcMedia     *media,
                    const gchar *uri)
{
  GFile *file;
  ArtRequest *request;

  media->art_generation++;
  gtk_image_set_from_icon_name (GTK_IMAGE (media->cover),
                                "audio-x-generic-symbolic",
                                GTK_ICON_SIZE_BUTTON);
  gtk_image_set_pixel_size (GTK_IMAGE (media->cover), 28);
  gtk_widget_set_tooltip_text (media->cover, NULL);
  if (uri == NULL || *uri == '\0')
    return;

  file = g_uri_peek_scheme (uri) ? g_file_new_for_uri (uri)
                                  : g_file_new_for_path (uri);
  request = g_new0 (ArtRequest, 1);
  request->media = media_ref (media);
  request->generation = media->art_generation;
  g_file_load_contents_async (file, media->cancel, art_loaded, request);
  g_object_unref (file);
}

static void
media_apply_properties (CcMedia *media,
                        GVariant *properties)
{
  GVariant *metadata;
  gchar *title, *artist, *art_url, *status;
  gint64 position;

  status = variant_string (properties, "PlaybackStatus");
  if (status)
    {
      g_free (media->playback_status);
      media->playback_status = status;
    }
  if (g_variant_lookup (properties, "Position", "x", &position))
    {
      media->position_us = MAX ((gint64) 0, position);
      media->position_updated_at = g_get_monotonic_time ();
    }
  g_variant_lookup (properties, "CanControl", "b", &media->can_control);
  g_variant_lookup (properties, "CanGoPrevious", "b", &media->can_go_previous);
  g_variant_lookup (properties, "CanGoNext", "b", &media->can_go_next);
  g_variant_lookup (properties, "CanPlay", "b", &media->can_play);
  g_variant_lookup (properties, "CanPause", "b", &media->can_pause);

  metadata = g_variant_lookup_value (properties, "Metadata",
                                      G_VARIANT_TYPE_VARDICT);
  title = metadata ? variant_string (metadata, "xesam:title") : NULL;
  artist = metadata ? variant_string_array (metadata, "xesam:artist") : NULL;
  art_url = metadata ? variant_string (metadata, "mpris:artUrl") : NULL;
  media->duration_us = 0;
  if (metadata)
    g_variant_lookup (metadata, "mpris:length", "x", &media->duration_us);
  media->duration_us = MAX ((gint64) 0, media->duration_us);

  gtk_label_set_text (GTK_LABEL (media->title),
                      title && *title ? title : "Nothing playing");
  gtk_label_set_text (GTK_LABEL (media->artist), artist ? artist : "");
  if (g_strcmp0 (media->art_url, art_url) != 0)
    {
      g_free (media->art_url);
      media->art_url = g_strdup (art_url);
      media_load_artwork (media, art_url);
    }
  media_update_time (media);
  media_update_position_timer (media);
  media_update_buttons (media);

  g_free (title);
  g_free (artist);
  g_free (art_url);
  g_clear_pointer (&metadata, g_variant_unref);
}

static void
media_seeked (GDBusConnection *connection,
              const gchar     *sender_name,
              const gchar     *object_path,
              const gchar     *interface_name,
              const gchar     *signal_name,
              GVariant        *parameters,
              gpointer         user_data)
{
  CcMedia *media = user_data;
  gint64 position;

  if (media->disposed)
    return;
  g_variant_get (parameters, "(x)", &position);
  media->position_us = MAX ((gint64) 0, position);
  media->position_updated_at = g_get_monotonic_time ();
  media_update_time (media);
}

static void
media_read_player_done (GObject      *source,
                        GAsyncResult *result,
                        gpointer      user_data)
{
  PlayerRequest *request = user_data;
  CcMedia *media = request->media;
  GError *error = NULL;
  GVariant *reply;

  reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source),
                                         result, &error);
  if (media->disposed || request->generation != media->player_generation ||
      g_strcmp0 (request->player, media->player) != 0)
    goto out;
  if (reply == NULL)
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        {
          gtk_widget_set_tooltip_text (media->title, error->message);
          g_warning ("Could not read MPRIS player state: %s", error->message);
        }
      goto out;
    }

  {
    GVariant *properties = g_variant_get_child_value (reply, 0);
    media_apply_properties (media, properties);
    g_variant_unref (properties);
  }

out:
  g_clear_pointer (&reply, g_variant_unref);
  g_clear_error (&error);
  player_request_free (request);
}

static void
media_read_player (CcMedia *media)
{
  PlayerRequest *request;

  if (media->connection == NULL || media->player == NULL || media->disposed)
    return;

  request = g_new0 (PlayerRequest, 1);
  request->media = media_ref (media);
  request->player = g_strdup (media->player);
  request->generation = media->player_generation;
  g_dbus_connection_call (media->connection, media->player, MPRIS_PATH,
                          PROPERTIES_IFACE, "GetAll",
                          g_variant_new ("(s)", MPRIS_PLAYER),
                          G_VARIANT_TYPE ("(a{sv})"),
                          G_DBUS_CALL_FLAGS_NONE, -1, media->cancel,
                          media_read_player_done, request);
}

static void
media_player_properties_changed (GDBusConnection *connection,
                                 const gchar     *sender_name,
                                 const gchar     *object_path,
                                 const gchar     *interface_name,
                                 const gchar     *signal_name,
                                 GVariant        *parameters,
                                 gpointer         user_data)
{
  CcMedia *media = user_data;

  if (!media->disposed)
    media_read_player (media);
}

static void
media_select_player (CcMedia     *media,
                     const gchar *player)
{
  if (g_strcmp0 (media->player, player) == 0)
    {
      media_read_player (media);
      return;
    }

  if (media->player_signal_id)
    {
      g_dbus_connection_signal_unsubscribe (media->connection,
                                             media->player_signal_id);
      media->player_signal_id = 0;
    }
  if (media->seeked_signal_id)
    {
      g_dbus_connection_signal_unsubscribe (media->connection,
                                             media->seeked_signal_id);
      media->seeked_signal_id = 0;
    }
  g_free (media->player);
  media->player = g_strdup (player);
  media->player_generation++;
  g_clear_pointer (&media->playback_status, g_free);
  g_clear_pointer (&media->art_url, g_free);
  media->position_us = 0;
  media->duration_us = 0;
  media->position_updated_at = 0;
  media->can_control = FALSE;
  media->can_go_previous = FALSE;
  media->can_go_next = FALSE;
  media->can_play = FALSE;
  media->can_pause = FALSE;
  gtk_label_set_text (GTK_LABEL (media->title), "Loading player…");
  gtk_label_set_text (GTK_LABEL (media->artist), "");
  media_update_position_timer (media);
  media_update_time (media);
  media_load_artwork (media, NULL);

  media->player_signal_id = g_dbus_connection_signal_subscribe (
      media->connection, media->player, PROPERTIES_IFACE, "PropertiesChanged",
      MPRIS_PATH, MPRIS_PLAYER, G_DBUS_SIGNAL_FLAGS_NONE,
      media_player_properties_changed, media_ref (media),
      (GDestroyNotify) media_unref);
  media->seeked_signal_id = g_dbus_connection_signal_subscribe (
      media->connection, media->player, MPRIS_PLAYER, "Seeked", MPRIS_PATH,
      NULL, G_DBUS_SIGNAL_FLAGS_NONE, media_seeked, media_ref (media),
      (GDestroyNotify) media_unref);
  media_read_player (media);
}

static void media_probe_next (CcMedia *media);

static void
media_probe_done (GObject      *source,
                 GAsyncResult *result,
                 gpointer      user_data)
{
  PlayerRequest *request = user_data;
  CcMedia *media = request->media;
  GError *error = NULL;
  GVariant *reply, *wrapped = NULL, *value = NULL;
  const gchar *status = NULL;

  reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source),
                                         result, &error);
  if (media->disposed || request->generation != media->probe_generation)
    goto out;

  if (reply)
    {
      wrapped = g_variant_get_child_value (reply, 0);
      value = g_variant_get_variant (wrapped);
      if (g_variant_is_of_type (value, G_VARIANT_TYPE_STRING))
        status = g_variant_get_string (value, NULL);
      if (g_strcmp0 (status, "Playing") == 0)
        {
          media_select_player (media, request->player);
          goto out;
        }
    }

  if (media->probe_index == 0 && media->fallback_player == NULL)
    media->fallback_player = g_strdup (request->player);
  media->probe_index++;
  media_probe_next (media);

out:
  g_clear_pointer (&value, g_variant_unref);
  g_clear_pointer (&wrapped, g_variant_unref);
  g_clear_pointer (&reply, g_variant_unref);
  g_clear_error (&error);
  player_request_free (request);
}

static void
media_probe_next (CcMedia *media)
{
  PlayerRequest *request;
  const gchar *player;

  if (media->disposed)
    return;
  if (media->probe_index >= media->players->len)
    {
      if (media->fallback_player)
        media_select_player (media, media->fallback_player);
      else
        {
          g_clear_pointer (&media->player, g_free);
          media_set_idle (media, "No music player", "");
        }
      return;
    }

  player = g_ptr_array_index (media->players, media->probe_index);
  request = g_new0 (PlayerRequest, 1);
  request->media = media_ref (media);
  request->player = g_strdup (player);
  request->generation = media->probe_generation;
  g_dbus_connection_call (media->connection, player, MPRIS_PATH,
                          PROPERTIES_IFACE, "Get",
                          g_variant_new ("(ss)", MPRIS_PLAYER, "PlaybackStatus"),
                          G_VARIANT_TYPE ("(v)"),
                          G_DBUS_CALL_FLAGS_NONE, -1, media->cancel,
                          media_probe_done, request);
}

static void
media_list_players_done (GObject      *source,
                         GAsyncResult *result,
                         gpointer      user_data)
{
  CcMedia *media = user_data;
  GError *error = NULL;
  GVariant *reply;
  gchar **names = NULL;
  guint i;
  gboolean current_present = FALSE;

  reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source),
                                         result, &error);
  if (media->disposed)
    goto out;
  if (reply == NULL)
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        {
          gtk_widget_set_tooltip_text (media->title, error->message);
          g_warning ("Could not list MPRIS players: %s", error->message);
        }
      goto out;
    }

  g_variant_get (reply, "(^as)", &names);
  g_ptr_array_set_size (media->players, 0);
  if (media->player)
    for (i = 0; names[i] != NULL; i++)
      if (g_str_equal (names[i], media->player))
        {
          g_ptr_array_add (media->players, g_strdup (names[i]));
          current_present = TRUE;
          break;
        }
  for (i = 0; names[i] != NULL; i++)
    if (g_str_has_prefix (names[i], MPRIS_PREFIX) &&
        (!current_present || !g_str_equal (names[i], media->player)))
      g_ptr_array_add (media->players, g_strdup (names[i]));

  g_strfreev (names);
  media->probe_generation++;
  media->probe_index = 0;
  g_clear_pointer (&media->fallback_player, g_free);
  if (media->players->len == 0)
    {
      if (media->player_signal_id)
        {
          g_dbus_connection_signal_unsubscribe (media->connection,
                                                 media->player_signal_id);
          media->player_signal_id = 0;
        }
      if (media->seeked_signal_id)
        {
          g_dbus_connection_signal_unsubscribe (media->connection,
                                                 media->seeked_signal_id);
          media->seeked_signal_id = 0;
        }
      g_clear_pointer (&media->player, g_free);
      media->player_generation++;
      media_set_idle (media, "No music player", "");
    }
  else
    media_probe_next (media);

out:
  g_clear_pointer (&reply, g_variant_unref);
  g_clear_error (&error);
  media_unref (media);
}

static void
media_list_players (CcMedia *media)
{
  if (media->connection == NULL || media->disposed)
    return;

  g_dbus_connection_call (media->connection, DBUS_NAME, DBUS_PATH,
                          DBUS_INTERFACE, "ListNames", NULL,
                          G_VARIANT_TYPE ("(as)"),
                          G_DBUS_CALL_FLAGS_NONE, -1, media->cancel,
                          media_list_players_done, media_ref (media));
}

static gboolean
media_refresh_timeout (gpointer user_data)
{
  CcMedia *media = user_data;

  media->refresh_timeout = 0;
  media_list_players (media);
  return G_SOURCE_REMOVE;
}

static void
media_name_owner_changed (GDBusConnection *connection,
                          const gchar     *sender_name,
                          const gchar     *object_path,
                          const gchar     *interface_name,
                          const gchar     *signal_name,
                          GVariant        *parameters,
                          gpointer         user_data)
{
  CcMedia *media = user_data;
  const gchar *name, *old_owner, *new_owner;

  if (media->disposed)
    return;
  g_variant_get (parameters, "(&s&s&s)", &name, &old_owner, &new_owner);
  if (!g_str_has_prefix (name, MPRIS_PREFIX))
    return;
  if (media->refresh_timeout)
    g_source_remove (media->refresh_timeout);
  media->refresh_timeout = g_timeout_add (100, media_refresh_timeout, media);
}

static void
media_bus_ready (GObject      *source,
                 GAsyncResult *result,
                 gpointer      user_data)
{
  CcMedia *media = user_data;
  GError *error = NULL;

  media->connection = g_bus_get_finish (result, &error);
  if (media->disposed)
    goto out;
  if (media->connection == NULL)
    {
      gtk_widget_set_tooltip_text (media->title, error->message);
      g_warning ("Could not connect to the session bus for MPRIS: %s",
                 error->message);
      goto out;
    }

  media->bus_signal_id = g_dbus_connection_signal_subscribe (
      media->connection, DBUS_NAME, DBUS_INTERFACE, "NameOwnerChanged",
      DBUS_PATH, NULL, G_DBUS_SIGNAL_FLAGS_NONE,
      media_name_owner_changed, media_ref (media),
      (GDestroyNotify) media_unref);
  media_list_players (media);

out:
  g_clear_error (&error);
  media_unref (media);
}

static void
media_method_done (GObject      *source,
                   GAsyncResult *result,
                   gpointer      user_data)
{
  PlayerRequest *request = user_data;
  GError *error = NULL;
  GVariant *reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source),
                                                    result, &error);

  if (!request->media->disposed && error &&
      !g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    {
      gtk_widget_set_tooltip_text (request->media->title, error->message);
      g_warning ("MPRIS command %s failed: %s",
                 request->player, error->message);
    }
  g_clear_pointer (&reply, g_variant_unref);
  g_clear_error (&error);
  player_request_free (request);
}

static void
media_call_method (CcMedia     *media,
                   const gchar *method)
{
  PlayerRequest *request;

  if (media->disposed || media->connection == NULL || media->player == NULL)
    return;

  request = g_new0 (PlayerRequest, 1);
  request->media = media_ref (media);
  request->player = g_strdup (method);
  request->generation = media->player_generation;
  g_dbus_connection_call (media->connection, media->player, MPRIS_PATH,
                          MPRIS_PLAYER, method, NULL, G_VARIANT_TYPE_UNIT,
                          G_DBUS_CALL_FLAGS_NONE, -1, media->cancel,
                          media_method_done, request);
}

static void
previous_clicked (GtkButton *button,
                  gpointer   user_data)
{
  media_call_method (user_data, "Previous");
}

static void
play_pause_clicked (GtkButton *button,
                    gpointer   user_data)
{
  CcMedia *media = user_data;
  media_call_method (media, g_strcmp0 (media->playback_status, "Playing") == 0
                            ? "Pause" : "Play");
}

static void
next_clicked (GtkButton *button,
              gpointer   user_data)
{
  media_call_method (user_data, "Next");
}

static GtkWidget *
make_media_button (const gchar *icon_name,
                   const gchar *tooltip)
{
  GtkWidget *button = gtk_button_new ();
  GtkWidget *image = gtk_image_new_from_icon_name (icon_name, GTK_ICON_SIZE_BUTTON);

  gtk_button_set_relief (GTK_BUTTON (button), GTK_RELIEF_NONE);
  gtk_style_context_add_class (gtk_widget_get_style_context (button),
                               "cc-media-button");
  gtk_button_set_image (GTK_BUTTON (button), image);
  gtk_widget_set_tooltip_text (button, tooltip);
  gtk_widget_set_sensitive (button, FALSE);
  return button;
}

static void
media_widget_destroyed (gpointer user_data)
{
  CcMedia *media = user_data;

  media->disposed = TRUE;
  g_cancellable_cancel (media->cancel);
  if (media->refresh_timeout)
    g_source_remove (media->refresh_timeout);
  if (media->player_signal_id && media->connection)
    g_dbus_connection_signal_unsubscribe (media->connection,
                                           media->player_signal_id);
  if (media->seeked_signal_id && media->connection)
    g_dbus_connection_signal_unsubscribe (media->connection,
                                           media->seeked_signal_id);
  if (media->bus_signal_id && media->connection)
    g_dbus_connection_signal_unsubscribe (media->connection,
                                           media->bus_signal_id);
  media->player_signal_id = 0;
  media->seeked_signal_id = 0;
  media->bus_signal_id = 0;
  media_unref (media);
}

GtkWidget *
cc_media_new (void)
{
  CcMedia *media = g_new0 (CcMedia, 1);
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  GtkWidget *row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget *details = gtk_box_new (GTK_ORIENTATION_VERTICAL, 2);
  GtkWidget *playback_row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *progress_row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
  GtkWidget *buttons = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *artwork_frame = gtk_event_box_new ();

  media->refs = 1;
  media->cancel = g_cancellable_new ();
  media->players = g_ptr_array_new_with_free_func (g_free);
  media->cover = gtk_image_new_from_icon_name ("audio-x-generic-symbolic",
                                                GTK_ICON_SIZE_BUTTON);
  gtk_image_set_pixel_size (GTK_IMAGE (media->cover), 28);
  gtk_widget_set_size_request (media->cover, COVER_SIZE, COVER_SIZE);
  gtk_widget_set_margin_start (media->cover, 0);
  gtk_widget_set_margin_end (media->cover, 0);
  gtk_widget_set_margin_top (media->cover, 0);
  gtk_widget_set_margin_bottom (media->cover, 0);
  gtk_style_context_add_class (gtk_widget_get_style_context (artwork_frame),
                               "cc-artwork");
  gtk_widget_set_halign (media->cover, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (media->cover, GTK_ALIGN_CENTER);
  gtk_widget_set_size_request (artwork_frame, COVER_SIZE, COVER_SIZE);
  gtk_container_add (GTK_CONTAINER (artwork_frame), media->cover);
  media->title = gtk_label_new ("Looking for a music player…");
  media->artist = gtk_label_new ("");
  media->elapsed_label = gtk_label_new ("00:00");
  media->duration_label = gtk_label_new ("--:--");
  media->progress = gtk_progress_bar_new ();
  gtk_progress_bar_set_show_text (GTK_PROGRESS_BAR (media->progress), FALSE);
  gtk_widget_set_size_request (media->progress, -1, 4);
  gtk_widget_set_hexpand (media->progress, TRUE);
  gtk_style_context_add_class (gtk_widget_get_style_context (media->progress),
                               "cc-media-progress");
  gtk_label_set_xalign (GTK_LABEL (media->title), 0.5);
  gtk_label_set_xalign (GTK_LABEL (media->artist), 0.5);
  gtk_label_set_xalign (GTK_LABEL (media->elapsed_label), 0.5);
  gtk_label_set_xalign (GTK_LABEL (media->duration_label), 0.5);
  gtk_label_set_ellipsize (GTK_LABEL (media->title), PANGO_ELLIPSIZE_END);
  gtk_label_set_ellipsize (GTK_LABEL (media->artist), PANGO_ELLIPSIZE_END);
  gtk_label_set_max_width_chars (GTK_LABEL (media->title), 28);
  gtk_label_set_max_width_chars (GTK_LABEL (media->artist), 28);
  gtk_label_set_max_width_chars (GTK_LABEL (media->elapsed_label), 6);
  gtk_label_set_max_width_chars (GTK_LABEL (media->duration_label), 6);
  gtk_label_set_single_line_mode (GTK_LABEL (media->title), TRUE);
  gtk_label_set_single_line_mode (GTK_LABEL (media->artist), TRUE);
  gtk_label_set_single_line_mode (GTK_LABEL (media->elapsed_label), TRUE);
  gtk_label_set_single_line_mode (GTK_LABEL (media->duration_label), TRUE);
  gtk_widget_set_tooltip_text (media->elapsed_label, "Elapsed time");
  gtk_widget_set_tooltip_text (media->duration_label, "Track duration");
  gtk_style_context_add_class (gtk_widget_get_style_context (media->elapsed_label),
                               "cc-media-time");
  gtk_style_context_add_class (gtk_widget_get_style_context (media->duration_label),
                               "cc-media-time");
  gtk_widget_set_hexpand (details, TRUE);
  gtk_widget_set_valign (GTK_WIDGET (details), GTK_ALIGN_CENTER);
  gtk_widget_set_halign (media->title, GTK_ALIGN_FILL);
  gtk_widget_set_halign (media->artist, GTK_ALIGN_FILL);
  gtk_widget_set_tooltip_text (media->title, "MPRIS media player");

  media->previous = make_media_button ("media-skip-backward-symbolic",
                                       "Previous track");
  media->play_pause = make_media_button ("media-playback-start-symbolic",
                                         "Play or pause");
  media->next = make_media_button ("media-skip-forward-symbolic", "Next track");
  gtk_box_set_homogeneous (GTK_BOX (buttons), TRUE);
  gtk_widget_set_halign (buttons, GTK_ALIGN_END);
  gtk_box_pack_start (GTK_BOX (buttons), media->previous, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (buttons), media->play_pause, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (buttons), media->next, FALSE, FALSE, 0);
  gtk_widget_set_halign (buttons, GTK_ALIGN_CENTER);
  gtk_widget_set_hexpand (buttons, TRUE);
  gtk_widget_set_halign (playback_row, GTK_ALIGN_FILL);
  gtk_widget_set_hexpand (playback_row, TRUE);
  gtk_widget_set_hexpand (buttons, TRUE);
  gtk_style_context_add_class (gtk_widget_get_style_context (media->title),
                               "cc-media-title");
  gtk_style_context_add_class (gtk_widget_get_style_context (media->artist),
                               "cc-media-artist");
  gtk_box_pack_start (GTK_BOX (details), media->title, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (details), media->artist, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (progress_row), media->progress, TRUE, TRUE, 0);
  gtk_box_pack_start (GTK_BOX (details), progress_row, FALSE, FALSE, 2);
  gtk_box_pack_start (GTK_BOX (playback_row), media->elapsed_label, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (playback_row), buttons, TRUE, TRUE, 0);
  gtk_box_pack_start (GTK_BOX (playback_row), media->duration_label, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (details), playback_row, TRUE, TRUE, 0);
  gtk_box_pack_start (GTK_BOX (row), artwork_frame, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (row), details, TRUE, TRUE, 0);

  gtk_box_pack_start (GTK_BOX (box), row, FALSE, FALSE, 0);
  g_signal_connect (media->previous, "clicked",
                    G_CALLBACK (previous_clicked), media);
  g_signal_connect (media->play_pause, "clicked",
                    G_CALLBACK (play_pause_clicked), media);
  g_signal_connect (media->next, "clicked", G_CALLBACK (next_clicked), media);
  g_object_set_data (G_OBJECT (box), "cc-media", media);
  g_object_set_data_full (G_OBJECT (box), "cc-media-owner", media,
                          media_widget_destroyed);
  media_update_time (media);
  gtk_widget_show_all (box);

  g_bus_get (G_BUS_TYPE_SESSION, media->cancel, media_bus_ready,
             media_ref (media));
  return box;
}

void
cc_media_refresh (GtkWidget *widget)
{
  CcMedia *media;

  if (widget == NULL)
    return;
  media = g_object_get_data (G_OBJECT (widget), "cc-media");
  if (media == NULL || media->disposed)
    return;
  media_list_players (media);
}
