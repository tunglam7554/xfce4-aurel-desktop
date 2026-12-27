#include "ui/controls.h"

typedef enum {
  COMMAND_BRIGHTNESS,
  COMMAND_BRIGHTNESS_MAX,
  COMMAND_SET_BRIGHTNESS,
  COMMAND_VOLUME,
  COMMAND_SET_VOLUME,
  COMMAND_MUTE_STATUS,
  COMMAND_TOGGLE_MUTE
} CommandKind;

typedef struct {
  guint        refs;
  gboolean     disposed;
  gboolean     updating;
  GtkWidget   *brightness;
  GtkWidget   *volume;
  GtkWidget   *brightness_settings;
  GtkWidget   *volume_settings;
  GtkWidget   *volume_mute_button;
  GtkWidget   *volume_icon;
  gchar       *brightness_helper;
  gchar       *pkexec;
  gchar       *pactl;
  gchar       *power_manager_settings;
  gchar       *audio_mixer;
  gint         max_brightness;
  gint         brightness_level;
  gboolean     volume_muted;
  guint        brightness_timeout;
  guint        volume_timeout;
} CcControls;

typedef struct {
  CcControls  *controls;
  CommandKind  kind;
} CommandData;

static void run_command (CcControls *controls,
                         CommandKind kind,
                         const gchar *program,
                         const gchar *arg1,
                         const gchar *arg2,
                         const gchar *arg3);

static void
update_volume_icon (CcControls *controls)
{
  const gchar *icon_name;
  guint value = (guint) gtk_range_get_value (GTK_RANGE (controls->volume));

  if (controls->volume_muted)
    icon_name = "audio-volume-muted-symbolic";
  else if (value <= 33)
    icon_name = "audio-volume-low-symbolic";
  else if (value <= 66)
    icon_name = "audio-volume-medium-symbolic";
  else
    icon_name = "audio-volume-high-symbolic";

  gtk_image_set_from_icon_name (GTK_IMAGE (controls->volume_icon), icon_name,
                                GTK_ICON_SIZE_MENU);
  gtk_widget_set_tooltip_text (controls->volume_mute_button,
                               controls->volume_muted ? "Unmute" : "Mute");
}

static void
volume_mute_clicked (GtkButton *button,
                     gpointer   user_data)
{
  CcControls *controls = user_data;

  if (controls->pactl == NULL || controls->disposed)
    return;
  run_command (controls, COMMAND_TOGGLE_MUTE, controls->pactl,
               "set-sink-mute", "@DEFAULT_SINK@", "toggle");
}

static CcControls *
controls_ref (CcControls *controls)
{
  controls->refs++;
  return controls;
}

static void
controls_unref (CcControls *controls)
{
  if (--controls->refs != 0)
    return;

  g_free (controls->brightness_helper);
  g_free (controls->pkexec);
  g_free (controls->pactl);
  g_free (controls->power_manager_settings);
  g_free (controls->audio_mixer);
  g_free (controls);
}

static gchar *
find_program (const gchar *name,
              const gchar *fallback)
{
  gchar *path = g_find_program_in_path (name);

  if (path == NULL && g_file_test (fallback, G_FILE_TEST_IS_EXECUTABLE))
    path = g_strdup (fallback);
  return path;
}

static void
set_control_error (GtkWidget *scale,
                   const gchar *message)
{
  gtk_widget_set_tooltip_text (scale, message);
  gtk_widget_set_sensitive (scale, FALSE);
}

static void
set_scale_value (CcControls *controls,
                 GtkWidget *scale,
                 gdouble value)
{
  controls->updating = TRUE;
  gtk_range_set_value (GTK_RANGE (scale), CLAMP (value, 0, 100));
  controls->updating = FALSE;
}

static gboolean
parse_integer (const gchar *text,
               gint       *value)
{
  gchar *end = NULL;
  gint64 parsed;

  if (text == NULL)
    return FALSE;
  parsed = g_ascii_strtoll (text, &end, 10);
  if (end == text || parsed < 0 || parsed > G_MAXINT)
    return FALSE;
  while (g_ascii_isspace (*end))
    end++;
  if (*end != '\0')
    return FALSE;

  *value = (gint) parsed;
  return TRUE;
}

static gboolean
parse_volume_percent (const gchar *text,
                      gint       *value)
{
  const gchar *p;

  if (text == NULL)
    return FALSE;
  for (p = text; *p != '\0'; p++)
    if (g_ascii_isdigit (*p))
      {
        gchar *end = NULL;
        gdouble parsed = g_ascii_strtod (p, &end);
        if (end != p && *end == '%')
          {
            *value = CLAMP ((gint) parsed, 0, 150);
            return TRUE;
          }
        p = end > p ? end - 1 : p;
      }

  return FALSE;
}

static void
command_data_free (CommandData *data)
{
  controls_unref (data->controls);
  g_free (data);
}

static void
command_done (GObject      *source,
              GAsyncResult *result,
              gpointer      user_data)
{
  CommandData *data = user_data;
  CcControls *controls = data->controls;
  GSubprocess *process = G_SUBPROCESS (source);
  GError *error = NULL;
  gchar *stdout_text = NULL;
  gchar *stderr_text = NULL;
  gboolean ok;
  gint value;

  ok = g_subprocess_communicate_utf8_finish (process, result,
                                              &stdout_text, &stderr_text,
                                              &error);
  if (controls->disposed)
    goto out;

  if (!ok || !g_subprocess_get_successful (process))
    {
      const gchar *message = error ? error->message :
                             (stderr_text && *stderr_text ? stderr_text :
                              "Command failed");
      GtkWidget *scale = data->kind == COMMAND_BRIGHTNESS ||
                         data->kind == COMMAND_BRIGHTNESS_MAX ||
                         data->kind == COMMAND_SET_BRIGHTNESS
                           ? controls->brightness : controls->volume;
      gtk_widget_set_tooltip_text (scale, message);
      if (data->kind == COMMAND_BRIGHTNESS_MAX ||
          data->kind == COMMAND_VOLUME)
        gtk_widget_set_sensitive (scale, FALSE);
      g_warning ("Quick Settings control failed: %s", message);
      goto out;
    }

  switch (data->kind)
    {
    case COMMAND_BRIGHTNESS_MAX:
      if (parse_integer (stdout_text, &value) && value > 0)
        {
          controls->max_brightness = value;
          if (controls->brightness_level >= 0)
            {
              gtk_widget_set_sensitive (controls->brightness, TRUE);
              set_scale_value (controls, controls->brightness,
                               100.0 * controls->brightness_level / value);
            }
        }
      else
        set_control_error (controls->brightness,
                           "No adjustable backlight was found");
      break;

    case COMMAND_BRIGHTNESS:
      if (parse_integer (stdout_text, &value))
        {
          controls->brightness_level = value;
          if (controls->max_brightness > 0)
            {
              gtk_widget_set_sensitive (controls->brightness, TRUE);
              gtk_widget_set_tooltip_text (controls->brightness, "Brightness");
              set_scale_value (controls, controls->brightness,
                               100.0 * value / controls->max_brightness);
            }
        }
      break;

    case COMMAND_VOLUME:
      if (parse_volume_percent (stdout_text, &value))
        {
          gtk_widget_set_sensitive (controls->volume, TRUE);
          gtk_widget_set_tooltip_text (controls->volume, "Volume");
          set_scale_value (controls, controls->volume, value);
          update_volume_icon (controls);
        }
      else
        set_control_error (controls->volume, "Could not read the audio volume");
      break;

    case COMMAND_MUTE_STATUS:
      if (stdout_text && strstr (stdout_text, "Mute: ") != NULL)
        {
          controls->volume_muted = strstr (stdout_text, "Mute: yes") != NULL;
          update_volume_icon (controls);
        }
      break;

    case COMMAND_TOGGLE_MUTE:
      run_command (controls, COMMAND_MUTE_STATUS, controls->pactl,
                   "get-sink-mute", "@DEFAULT_SINK@", NULL);
      break;

    case COMMAND_SET_BRIGHTNESS:
      gtk_widget_set_tooltip_text (controls->brightness, "Brightness");
      break;

    case COMMAND_SET_VOLUME:
      gtk_widget_set_tooltip_text (controls->volume, "Volume");
      break;
    }

out:
  g_clear_error (&error);
  g_free (stdout_text);
  g_free (stderr_text);
  command_data_free (data);
}

static void
run_command (CcControls *controls,
             CommandKind kind,
             const gchar *program,
             const gchar *arg1,
             const gchar *arg2,
             const gchar *arg3)
{
  GError *error = NULL;
  GSubprocess *process;
  CommandData *data;

  process = g_subprocess_new (G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                              G_SUBPROCESS_FLAGS_STDERR_PIPE,
                              &error, program, arg1, arg2, arg3, NULL);
  if (process == NULL)
    {
      GtkWidget *scale = kind == COMMAND_BRIGHTNESS ||
                         kind == COMMAND_BRIGHTNESS_MAX ||
                         kind == COMMAND_SET_BRIGHTNESS
                           ? controls->brightness : controls->volume;
      gtk_widget_set_tooltip_text (scale, error->message);
      if (kind == COMMAND_BRIGHTNESS_MAX || kind == COMMAND_VOLUME)
        gtk_widget_set_sensitive (scale, FALSE);
      g_warning ("Could not start Quick Settings command: %s", error->message);
      g_error_free (error);
      return;
    }

  data = g_new0 (CommandData, 1);
  data->controls = controls_ref (controls);
  data->kind = kind;
  g_subprocess_communicate_utf8_async (process, NULL, NULL,
                                       command_done, data);
  g_object_unref (process);
}

static gboolean
apply_brightness (gpointer user_data)
{
  CcControls *controls = user_data;
  gint brightness;
  gchar value[16];

  controls->brightness_timeout = 0;
  if (controls->disposed || controls->max_brightness <= 0)
    return G_SOURCE_REMOVE;

  brightness = (gint) (gtk_range_get_value (GTK_RANGE (controls->brightness)) *
                       controls->max_brightness / 100.0 + 0.5);
  brightness = MAX (brightness,
                    cc_brightness_min_level (controls->max_brightness));
  controls->brightness_level = brightness;
  g_snprintf (value, sizeof value, "%d", brightness);
  run_command (controls, COMMAND_SET_BRIGHTNESS, controls->pkexec,
               controls->brightness_helper, "--set-brightness", value);
  return G_SOURCE_REMOVE;
}

static gboolean
apply_volume (gpointer user_data)
{
  CcControls *controls = user_data;
  gchar value[16];

  controls->volume_timeout = 0;
  if (controls->disposed)
    return G_SOURCE_REMOVE;

  g_snprintf (value, sizeof value, "%d%%",
              (gint) gtk_range_get_value (GTK_RANGE (controls->volume)));
  run_command (controls, COMMAND_SET_VOLUME, controls->pactl,
               "set-sink-volume", "@DEFAULT_SINK@", value);
  return G_SOURCE_REMOVE;
}

static void
brightness_changed (GtkRange *range,
                    gpointer  user_data)
{
  CcControls *controls = user_data;

  if (controls->updating || controls->disposed)
    return;
  if (controls->brightness_timeout)
    g_source_remove (controls->brightness_timeout);
  controls->brightness_timeout = g_timeout_add (120, apply_brightness, controls);
}

static void
volume_changed (GtkRange *range,
                gpointer  user_data)
{
  CcControls *controls = user_data;

  if (controls->updating || controls->disposed)
    return;
  update_volume_icon (controls);
  if (controls->volume_timeout)
    g_source_remove (controls->volume_timeout);
  controls->volume_timeout = g_timeout_add (120, apply_volume, controls);
}

static gchar *
format_percent (GtkScale *scale,
                gdouble   value,
                gpointer  user_data)
{
  return g_strdup_printf ("%d%%", (gint) value);
}

static void
open_settings_app (GtkButton *button,
                   gpointer   user_data)
{
  const gchar *program = g_object_get_data (G_OBJECT (button),
                                             "cc-launch-command");
  GError *error = NULL;
  GSubprocess *process;

  if (program == NULL)
    return;

  process = g_subprocess_new (G_SUBPROCESS_FLAGS_STDOUT_SILENCE |
                              G_SUBPROCESS_FLAGS_STDERR_SILENCE,
                              &error, program, NULL);
  if (process == NULL)
    {
      gtk_widget_set_tooltip_text (GTK_WIDGET (button), error->message);
      g_warning ("Could not launch settings application: %s", error->message);
      g_error_free (error);
      return;
    }

  g_object_unref (process);
}

static GtkWidget *
make_slider (const gchar *icon_name,
             const gchar *tooltip,
             const gchar *settings_tooltip,
             gboolean     clickable_icon,
             GtkWidget **icon_button_out,
             GtkWidget **icon_image_out,
             GtkWidget **scale_out,
             GtkWidget **settings_out)
{
  GtkWidget *row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
  GtkWidget *icon_image = gtk_image_new_from_icon_name (icon_name,
                                                        GTK_ICON_SIZE_MENU);
  GtkWidget *icon = icon_image;
  GtkWidget *scale = gtk_scale_new_with_range (GTK_ORIENTATION_HORIZONTAL, 0, 100, 1);
  GtkWidget *settings = gtk_button_new_from_icon_name ("go-next-symbolic",
                                                        GTK_ICON_SIZE_MENU);

  gtk_widget_set_size_request (icon_image, 20, -1);
  if (clickable_icon)
    {
      icon = gtk_button_new ();
      gtk_button_set_relief (GTK_BUTTON (icon), GTK_RELIEF_NONE);
      gtk_widget_set_size_request (icon, 24, 24);
      gtk_widget_set_tooltip_text (icon, tooltip);
      gtk_container_add (GTK_CONTAINER (icon), icon_image);
      if (icon_button_out)
        *icon_button_out = icon;
      if (icon_image_out)
        *icon_image_out = icon_image;
    }
  else
    {
      icon = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
      gtk_widget_set_size_request (icon, 24, 24);
      gtk_widget_set_tooltip_text (icon, tooltip);
      gtk_box_pack_start (GTK_BOX (icon), icon_image, TRUE, FALSE, 0);
      gtk_widget_set_valign (icon_image, GTK_ALIGN_CENTER);
    }
  gtk_box_pack_start (GTK_BOX (row), icon, FALSE, FALSE, 0);
  gtk_scale_set_draw_value (GTK_SCALE (scale), TRUE);
  gtk_scale_set_digits (GTK_SCALE (scale), 0);
  gtk_scale_set_value_pos (GTK_SCALE (scale), GTK_POS_RIGHT);
  g_signal_connect (scale, "format-value", G_CALLBACK (format_percent), NULL);
  gtk_widget_set_hexpand (scale, TRUE);
  gtk_widget_set_tooltip_text (scale, tooltip);
  gtk_box_pack_start (GTK_BOX (row), scale, TRUE, TRUE, 0);
  gtk_button_set_relief (GTK_BUTTON (settings), GTK_RELIEF_NONE);
  gtk_widget_set_size_request (settings, 24, 24);
  gtk_widget_set_margin_start (settings, 10);
  gtk_widget_set_tooltip_text (settings, settings_tooltip);
  gtk_box_pack_start (GTK_BOX (row), settings, FALSE, FALSE, 0);
  *scale_out = scale;
  *settings_out = settings;
  return row;
}

static void
controls_widget_destroyed (gpointer data)
{
  CcControls *controls = data;

  controls->disposed = TRUE;
  if (controls->brightness_timeout)
    g_source_remove (controls->brightness_timeout);
  if (controls->volume_timeout)
    g_source_remove (controls->volume_timeout);
  controls_unref (controls);
}

GtkWidget *
cc_controls_new (void)
{
  CcControls *controls = g_new0 (CcControls, 1);
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 4);
  GtkWidget *brightness_row = make_slider ("display-brightness-symbolic",
                                            "Brightness", "Open Power Manager",
                                            TRUE, NULL, NULL,
                                            &controls->brightness,
                                            &controls->brightness_settings);
  GtkWidget *volume_row = make_slider ("audio-volume-high-symbolic", "Volume",
                                       "Open Audio Mixer", TRUE,
                                       &controls->volume_mute_button,
                                       &controls->volume_icon,
                                       &controls->volume,
                                       &controls->volume_settings);

  controls->refs = 1;
  controls->brightness_level = -1;
  gtk_range_set_range (GTK_RANGE (controls->brightness),
                       CC_BRIGHTNESS_MIN_PERCENT, 100);
  gtk_widget_set_sensitive (controls->brightness, FALSE);
  gtk_widget_set_sensitive (controls->volume, FALSE);
  gtk_range_set_value (GTK_RANGE (controls->brightness), 50);
  gtk_range_set_value (GTK_RANGE (controls->volume), 50);

  gtk_box_pack_start (GTK_BOX (box), brightness_row, TRUE, TRUE, 0);
  gtk_box_pack_start (GTK_BOX (box), volume_row, TRUE, TRUE, 0);

  g_signal_connect (controls->brightness, "value-changed",
                    G_CALLBACK (brightness_changed), controls);
  g_signal_connect (controls->volume, "value-changed",
                    G_CALLBACK (volume_changed), controls);
  g_signal_connect (controls->volume_mute_button, "clicked",
                    G_CALLBACK (volume_mute_clicked), controls);
  g_signal_connect (controls->brightness_settings, "clicked",
                    G_CALLBACK (open_settings_app), NULL);
  g_signal_connect (controls->volume_settings, "clicked",
                    G_CALLBACK (open_settings_app), NULL);
  g_object_set_data (G_OBJECT (box), "cc-controls", controls);
  g_object_set_data_full (G_OBJECT (box), "cc-controls-owner", controls,
                          controls_widget_destroyed);

  controls->brightness_helper = find_program (
      "xfpm-power-backlight-helper", "/usr/sbin/xfpm-power-backlight-helper");
  controls->pkexec = find_program ("pkexec", "/usr/bin/pkexec");
  controls->pactl = find_program ("pactl", "/usr/bin/pactl");
  controls->power_manager_settings = find_program (
      "xfce4-power-manager-settings", "/usr/bin/xfce4-power-manager-settings");
  controls->audio_mixer = find_program ("pavucontrol", "/usr/bin/pavucontrol");
  if (controls->audio_mixer == NULL)
    controls->audio_mixer = find_program ("xfce4-mixer", "/usr/bin/xfce4-mixer");
  if (controls->power_manager_settings)
    g_object_set_data (G_OBJECT (controls->brightness_settings),
                       "cc-launch-command", controls->power_manager_settings);
  else
    {
      gtk_widget_set_sensitive (controls->brightness_settings, FALSE);
      gtk_widget_set_tooltip_text (controls->brightness_settings,
                                   "Power Manager settings are unavailable");
    }
  if (controls->audio_mixer)
    g_object_set_data (G_OBJECT (controls->volume_settings),
                       "cc-launch-command", controls->audio_mixer);
  else
    {
      gtk_widget_set_sensitive (controls->volume_settings, FALSE);
      gtk_widget_set_tooltip_text (controls->volume_settings,
                                   "No audio mixer application was found");
    }

  if (controls->brightness_helper == NULL || controls->pkexec == NULL)
    set_control_error (controls->brightness,
                       "XFCE Power Manager backlight helper is unavailable");
  else
    {
      run_command (controls, COMMAND_BRIGHTNESS_MAX,
                   controls->brightness_helper, "--get-max-brightness", NULL, NULL);
      run_command (controls, COMMAND_BRIGHTNESS,
                   controls->brightness_helper, "--get-brightness", NULL, NULL);
    }

  if (controls->pactl == NULL)
    {
      set_control_error (controls->volume, "Install pactl to control audio volume");
      gtk_widget_set_sensitive (controls->volume_mute_button, FALSE);
      gtk_widget_set_tooltip_text (controls->volume_mute_button,
                                   "Install pactl to control audio volume");
    }
  else
    {
      run_command (controls, COMMAND_VOLUME, controls->pactl,
                   "get-sink-volume", "@DEFAULT_SINK@", NULL);
      run_command (controls, COMMAND_MUTE_STATUS, controls->pactl,
                   "get-sink-mute", "@DEFAULT_SINK@", NULL);
    }

  gtk_widget_show_all (box);
  return box;
}

void
cc_controls_refresh (GtkWidget *widget)
{
  CcControls *controls;

  if (widget == NULL)
    return;
  controls = g_object_get_data (G_OBJECT (widget), "cc-controls");
  if (controls == NULL || controls->disposed)
    return;

  if (controls->brightness_helper && controls->pkexec)
    {
      run_command (controls, COMMAND_BRIGHTNESS_MAX,
                   controls->brightness_helper, "--get-max-brightness", NULL, NULL);
      run_command (controls, COMMAND_BRIGHTNESS,
                   controls->brightness_helper, "--get-brightness", NULL, NULL);
    }
  if (controls->pactl)
    {
      run_command (controls, COMMAND_VOLUME, controls->pactl,
                   "get-sink-volume", "@DEFAULT_SINK@", NULL);
      run_command (controls, COMMAND_MUTE_STATUS, controls->pactl,
                   "get-sink-mute", "@DEFAULT_SINK@", NULL);
    }
}
