/* plugin/plugin.c - XFCE Panel plugin: panel button + popup placement. */
#include <gtk/gtk.h>
#include <libxfce4panel/libxfce4panel.h>
#include <libxfce4ui/libxfce4ui.h>
#include "core/log.h"
#include <xfconf/xfconf.h>
#ifdef HAVE_KEYBINDER
#include <keybinder.h>
#include <gdk/gdkx.h>
#endif

#include "core/manager.h"
#include "services/services.h"
#include "ui/popup.h"
#include "ui/controls.h"

#define REOPEN_GUARD_US (250 * 1000)   /* see toggle_popup() */
#define NM_NAME  "org.freedesktop.NetworkManager"
#define NM_PATH  "/org/freedesktop/NetworkManager"
#define NM_IFACE "org.freedesktop.NetworkManager"
#define BZ_NAME  "org.bluez"
#define BZ_ADAPTER "org.bluez.Adapter1"
#define BZ_DEVICE "org.bluez.Device1"
#define UPOWER_NAME "org.freedesktop.UPower"
#define UPOWER_PATH "/org/freedesktop/UPower/devices/DisplayDevice"
#define UPOWER_DEVICE "org.freedesktop.UPower.Device"
#define ICON_SPACING 6          /* gap between icons inside the cluster */
#define PILL_PAD_X   9          /* left/right padding of the capsule */
#define PILL_PAD_Y   4          /* top/bottom padding of the capsule */
#define PILL_ALPHA   0.80       /* capsule opacity while popup is open */
#define PILL_IDLE_ALPHA 0.15    /* fainter capsule while popup is closed */

typedef enum {
  STATUS_WIFI,
  STATUS_BLUETOOTH,
  STATUS_BATTERY,
  STATUS_SOUND_VOLUME,
  STATUS_SOUND_MUTE
} StatusKind;

typedef enum {
  VISIBILITY_AUTOSHOW,
  VISIBILITY_ALWAYS,
  VISIBILITY_HIDDEN
} IconVisibility;

#define SETTINGS_CHANNEL "xfce4-controlcenter-applet"

typedef struct {
  struct _Ctl *ctl;
  StatusKind kind;
} StatusRequest;

typedef struct _Ctl {
  guint            refs;
  gboolean         disposed;
  XfcePanelPlugin *plugin;
  GtkWidget       *button;
  GtkWidget       *pill;          /* icon cluster; capsule when active */
  GtkCssProvider  *pill_css;
  GtkWidget       *wifi_image;
  GtkWidget       *bluetooth_image;
  GtkWidget       *sound_image;
  GtkWidget       *battery_image;
  GtkWidget       *battery_item;
  GtkWidget       *battery_percent_label;
  GtkWidget       *gear_image;
  GtkWidget       *settings_dialog;
  XfconfChannel   *settings;
  IconVisibility   visibility[4];
  GDBusConnection *system_bus;
  GDBusConnection *session_bus;
  GCancellable    *cancel;
  guint            wifi_signal;
  guint            wifi_details_signal;
  guint            bluetooth_signal;
  guint            bluetooth_device_signal;
  guint            bluetooth_objects_signal;
  guint            battery_signal;
  guint            owner_signal;
  gboolean         wifi_status_known;
  gboolean         bluetooth_status_known;
  gboolean         battery_status_known;
  gboolean         sound_status_known;
  gboolean         battery_present;
  gboolean         show_battery_percent;
  gdouble          battery_percentage;
  guint            battery_state;
  gboolean         wifi_enabled;
  gboolean         wifi_connected;
  gboolean         wifi_strength_known;
  guint            wifi_strength;
  guint            wifi_generation;
  gchar           *wifi_access_point;
  gchar           *pactl;
  gchar           *brightness_helper;
  gchar           *pkexec;
  gint             max_brightness;
  GSubprocess     *pactl_subprocess;
  GDataInputStream *pactl_stream;
  gboolean         sound_volume_known;
  gboolean         sound_muted_known;
  gboolean         sound_muted;
  guint            sound_volume;
  gboolean         volume_keys_enabled;
  gboolean         media_key_bound[5];
  guint            osd_notification_id;
  CcManager       *manager;   /* created lazily on first click */
  CcPopup         *popup;
  gint64           hidden_at;
} Ctl;

static void query_status (Ctl *c, StatusKind kind);
static void query_wifi_strength (Ctl *c, const gchar *active_connection);
static void update_status_visibility (Ctl *c);
static void on_configure_plugin (XfcePanelPlugin *plugin, Ctl *c);
static void popup_settings_requested (gpointer data);
static Ctl *ctl_ref (Ctl *c);
static void ctl_unref (Ctl *c);
#ifdef HAVE_KEYBINDER
static void volume_notification_done (GObject *source, GAsyncResult *result,
                                     gpointer data);
#endif

#ifdef HAVE_KEYBINDER
static const gchar *media_keys[] = {
  "XF86AudioRaiseVolume", "XF86AudioLowerVolume", "XF86AudioMute",
  "XF86MonBrightnessUp", "XF86MonBrightnessDown"
};

static void
show_osd (Ctl *c, const gchar *title, const gchar *icon, gint value)
{
  GVariantBuilder hints;
  GError *error = NULL;

  if (c->session_bus == NULL)
    c->session_bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, &error);
  if (c->session_bus == NULL)
    {
      g_debug ("cannot connect to notification service: %s", error->message);
      g_clear_error (&error);
      return;
    }

  g_variant_builder_init (&hints, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add (&hints, "{sv}", "value", g_variant_new_int32 (CLAMP (value, 0, 100)));
  g_variant_builder_add (&hints, "{sv}", "transient", g_variant_new_boolean (TRUE));
  g_dbus_connection_call (c->session_bus,
      "org.freedesktop.Notifications", "/org/freedesktop/Notifications",
      "org.freedesktop.Notifications", "Notify",
      g_variant_new ("(susss@as@a{sv}i)", "aurel-controlcenter",
                     c->osd_notification_id, icon,
                     title, "", g_variant_new_strv (NULL, 0),
                     g_variant_builder_end (&hints), 1800),
      NULL, G_DBUS_CALL_FLAGS_NONE, -1, NULL,
      volume_notification_done, ctl_ref (c));
}

static void
volume_notification_done (GObject *source, GAsyncResult *result, gpointer data)
{
  Ctl *c = data;
  GError *error = NULL;
  GVariant *reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source),
                                                    result, &error);
  if (reply != NULL)
    {
      g_variant_get (reply, "(u)", &c->osd_notification_id);
      g_variant_unref (reply);
    }
  else if (error != NULL)
    {
      g_debug ("volume OSD notification failed: %s", error->message);
      g_error_free (error);
    }
  ctl_unref (c);
}

static void
show_volume_osd (Ctl *c)
{
  guint volume = MIN (c->sound_volume, 100);
  const gchar *icon = c->sound_muted || c->sound_volume == 0 ? "audio-volume-muted-symbolic" :
                      c->sound_volume <= 33 ? "audio-volume-low-symbolic" :
                      c->sound_volume <= 66 ? "audio-volume-medium-symbolic" :
                      "audio-volume-high-symbolic";
  gchar *title = c->sound_muted ? g_strdup_printf ("Volume %u%% (muted)", volume) :
                                  g_strdup_printf ("Volume %u%%", volume);
  show_osd (c, title, icon, volume);
  g_free (title);
}

static gboolean
read_brightness (Ctl *c, gint *brightness)
{
  gchar *argv[] = { c->brightness_helper, "--get-brightness", NULL };
  gchar *output = NULL;
  gchar *end = NULL;
  gint status = 0;
  gint64 value;
  GError *error = NULL;

  if (c->brightness_helper == NULL || c->max_brightness <= 0 ||
      !g_spawn_sync (NULL, argv, NULL, G_SPAWN_SEARCH_PATH,
                     NULL, NULL, &output, NULL, &status, &error) ||
      !g_spawn_check_wait_status (status, &error))
    {
      g_clear_error (&error);
      g_free (output);
      return FALSE;
    }
  value = g_ascii_strtoll (output, &end, 10);
  while (end != NULL && g_ascii_isspace (*end)) end++;
  gboolean valid = end != NULL && end != output && *end == '\0' &&
                   value >= 0 && value <= c->max_brightness;
  g_free (output);
  if (!valid)
    return FALSE;
  *brightness = value;
  return TRUE;
}

static void
load_brightness_key_support (Ctl *c)
{
  gchar *argv[3];
  gchar *output = NULL;
  gchar *end = NULL;
  gint status = 0;
  gint64 max_value;
  GError *error = NULL;

  c->brightness_helper = g_find_program_in_path ("xfpm-power-backlight-helper");
  if (c->brightness_helper == NULL &&
      g_file_test ("/usr/sbin/xfpm-power-backlight-helper", G_FILE_TEST_IS_EXECUTABLE))
    c->brightness_helper = g_strdup ("/usr/sbin/xfpm-power-backlight-helper");
  c->pkexec = g_find_program_in_path ("pkexec");
  if (c->pkexec == NULL && g_file_test ("/usr/bin/pkexec", G_FILE_TEST_IS_EXECUTABLE))
    c->pkexec = g_strdup ("/usr/bin/pkexec");
  if (c->brightness_helper == NULL || c->pkexec == NULL)
    return;

  argv[0] = c->brightness_helper;
  argv[1] = "--get-max-brightness";
  argv[2] = NULL;
  if (!g_spawn_sync (NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL,
                     &output, NULL, &status, &error) ||
      !g_spawn_check_wait_status (status, &error))
    {
      g_clear_error (&error);
      g_free (output);
      return;
    }
  max_value = g_ascii_strtoll (output, &end, 10);
  while (end != NULL && g_ascii_isspace (*end)) end++;
  if (end != NULL && end != output && *end == '\0' &&
      max_value > 0 && max_value <= G_MAXINT)
    c->max_brightness = max_value;
  g_free (output);
}

static void
run_brightness_key (Ctl *c, gint direction)
{
  gint current, step, next;
  gchar value[24];
  gchar *title;
  gchar *argv[] = { c->pkexec, c->brightness_helper, "--set-brightness", value, NULL };
  GError *error = NULL;

  if (c->brightness_helper == NULL || c->pkexec == NULL ||
      !read_brightness (c, &current))
    return;
  step = MAX (1, (c->max_brightness + 19) / 20);
  next = CLAMP (current + direction * step,
                cc_brightness_min_level (c->max_brightness), c->max_brightness);
  g_snprintf (value, sizeof value, "%d", next);
  if (!g_spawn_async (NULL, argv, NULL, G_SPAWN_SEARCH_PATH |
                      G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                      NULL, NULL, NULL, &error))
    {
      g_warning ("cannot change brightness from keyboard shortcut: %s", error->message);
      g_error_free (error);
      return;
    }
  gint percent = (next * 100 + c->max_brightness / 2) / c->max_brightness;
  title = g_strdup_printf ("Brightness %d%%", percent);
  show_osd (c, title, "display-brightness-symbolic", percent);
  g_free (title);
}

static void
on_brightness_up_key (const gchar *key, gpointer data)
{
  run_brightness_key (data, 1);
}

static void
on_brightness_down_key (const gchar *key, gpointer data)
{
  run_brightness_key (data, -1);
}

static void
run_volume_key_command (Ctl *c, const gchar *arg)
{
  gchar *argv[] = { c->pactl, "set-sink-volume", "@DEFAULT_SINK@", (gchar *) arg, NULL };
  GError *error = NULL;

  if (c->pactl == NULL || c->disposed)
    return;
  if (!g_spawn_async (NULL, argv, NULL, G_SPAWN_SEARCH_PATH |
                      G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                      NULL, NULL, NULL, &error))
    {
      g_warning ("cannot change volume from keyboard shortcut: %s", error->message);
      g_error_free (error);
    }
}

static void
on_volume_raise_key (const gchar *key, gpointer data)
{
  Ctl *c = data;
  run_volume_key_command (c, "+5%");
  c->sound_volume = MIN (c->sound_volume + 5, 150);
  c->sound_muted = FALSE;
  show_volume_osd (c);
}

static void
on_volume_lower_key (const gchar *key, gpointer data)
{
  Ctl *c = data;
  run_volume_key_command (c, "-5%");
  c->sound_volume = c->sound_volume >= 5 ? c->sound_volume - 5 : 0;
  show_volume_osd (c);
}

static void
on_volume_mute_key (const gchar *key, gpointer data)
{
  Ctl *c = data;
  gchar *argv[] = { c->pactl, "set-sink-mute", "@DEFAULT_SINK@", "toggle", NULL };
  (void) key;
  if (c->pactl != NULL && !c->disposed)
    {
      g_spawn_async (NULL, argv, NULL, G_SPAWN_SEARCH_PATH |
                     G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                     NULL, NULL, NULL, NULL);
      c->sound_muted = !c->sound_muted;
      show_volume_osd (c);
    }
}

static void
set_volume_key_bindings (Ctl *c, gboolean enabled)
{
  KeybinderHandler binders[] = {
    on_volume_raise_key, on_volume_lower_key, on_volume_mute_key,
    on_brightness_up_key, on_brightness_down_key
  };
  if (!GDK_IS_X11_DISPLAY (gdk_display_get_default ()))
    return;
  if (enabled)
    {
      keybinder_init ();
      for (guint i = 0; i < G_N_ELEMENTS (media_keys); i++)
        {
          if (!c->media_key_bound[i] &&
              ((i < 3 && c->pactl != NULL) ||
               (i >= 3 && c->brightness_helper != NULL && c->pkexec != NULL &&
                c->max_brightness > 0)))
            {
              c->media_key_bound[i] = keybinder_bind (media_keys[i], binders[i], c);
              if (!c->media_key_bound[i])
                g_warning ("cannot grab %s; another application may already handle this key",
                           media_keys[i]);
            }
        }
    }
  else if (!enabled)
    {
      for (guint i = 0; i < G_N_ELEMENTS (media_keys); i++)
        if (c->media_key_bound[i])
          {
            keybinder_unbind (media_keys[i], binders[i]);
            c->media_key_bound[i] = FALSE;
          }
    }
}
#endif

static gboolean
icon_is_visible (Ctl *c, guint index, gboolean status_known)
{
  return c->visibility[index] == VISIBILITY_ALWAYS ||
         (c->visibility[index] == VISIBILITY_AUTOSHOW && status_known);
}

static Ctl *
ctl_ref (Ctl *c)
{
  c->refs++;
  return c;
}

static void
ctl_unref (Ctl *c)
{
  if (--c->refs != 0)
    return;
  g_clear_object (&c->system_bus);
  g_clear_object (&c->session_bus);
  g_clear_object (&c->cancel);
  g_free (c->pactl);
  g_free (c->brightness_helper);
  g_free (c->pkexec);
  g_free (c->wifi_access_point);
  g_free (c);
}

static void
status_request_free (StatusRequest *request)
{
  ctl_unref (request->ctl);
  g_free (request);
}

static void
set_status_icon (GtkWidget  *image,
                 const gchar * const *names,
                 const gchar *tooltip)
{
  GtkIconTheme *theme = gtk_icon_theme_get_default ();
  const gchar *selected = names[0];

  for (guint i = 0; names[i] != NULL; i++)
    if (gtk_icon_theme_has_icon (theme, names[i]))
      {
        selected = names[i];
        break;
      }

  gtk_image_set_from_icon_name (GTK_IMAGE (image), selected, GTK_ICON_SIZE_BUTTON);
  gtk_widget_set_tooltip_text (image, tooltip);
}

static void
set_wifi_status (Ctl       *c,
                 gboolean   enabled,
                 gboolean   connected,
                 const gchar *message)
{
  const gchar *names_excellent[] = {
    "network-wireless-signal-excellent-symbolic", "network-wireless-symbolic", NULL
  };
  const gchar *names_good[] = {
    "network-wireless-signal-good-symbolic", "network-wireless-symbolic", NULL
  };
  const gchar *names_ok[] = {
    "network-wireless-signal-ok-symbolic", "network-wireless-symbolic", NULL
  };
  const gchar *names_weak[] = {
    "network-wireless-signal-weak-symbolic", "network-wireless-symbolic", NULL
  };
  const gchar *names_idle[] = {
    "network-wireless-signal-none-symbolic",
    "network-wireless-symbolic", NULL
  };
  const gchar *names_off[] = {
    "network-wireless-offline-symbolic",
    "network-wireless-symbolic", NULL
  };
  const gchar * const *names;
  gchar *tooltip;

  if (!enabled)
    names = names_off;
  else if (!connected)
    names = names_idle;
  else if (!c->wifi_strength_known)
    names = names_good;
  else if (c->wifi_strength >= 80)
    names = names_excellent;
  else if (c->wifi_strength >= 55)
    names = names_good;
  else if (c->wifi_strength >= 30)
    names = names_ok;
  else if (c->wifi_strength > 0)
    names = names_weak;
  else
    names = names_idle;

  if (message)
    tooltip = g_strdup (message);
  else if (!enabled)
    tooltip = g_strdup ("Wi-Fi is off");
  else if (!connected)
    tooltip = g_strdup ("Wi-Fi is on, not connected");
  else if (c->wifi_strength_known)
    tooltip = g_strdup_printf ("Wi-Fi connected, signal %u%%",
                               c->wifi_strength);
  else
    tooltip = g_strdup ("Wi-Fi connected");

  c->wifi_status_known = message == NULL;
  set_status_icon (c->wifi_image, names, tooltip);
  update_status_visibility (c);
  g_free (tooltip);
}

static void
update_panel_width (Ctl *c)
{
  gint icon_size = xfce_panel_plugin_get_icon_size (c->plugin);

  gtk_image_set_pixel_size (GTK_IMAGE (c->battery_image), icon_size);
  /* natural size: the panel follows the width of the icon cluster */
  gtk_widget_set_size_request (GTK_WIDGET (c->plugin), -1, -1);
  gtk_widget_set_size_request (c->button, -1, -1);
  gtk_widget_queue_resize (c->button);
}

static void
update_status_visibility (Ctl *c)
{
  gboolean visible[4] = {
    icon_is_visible (c, 0, c->wifi_status_known),
    icon_is_visible (c, 1, c->bluetooth_status_known),
    icon_is_visible (c, 2, c->sound_status_known),
    icon_is_visible (c, 3, c->battery_status_known)
  };
  guint item_count = visible[0] + visible[1] + visible[2] + visible[3];

  gtk_widget_set_visible (c->wifi_image, visible[0]);
  gtk_widget_set_visible (c->bluetooth_image, visible[1]);
  gtk_widget_set_visible (c->sound_image, visible[2]);
  gtk_widget_set_visible (c->battery_item, visible[3]);
  gtk_widget_set_visible (c->battery_percent_label,
                          visible[3] && c->show_battery_percent);
  gtk_widget_set_visible (c->gear_image, item_count == 0);
  update_panel_width (c);
}

static void
set_bluetooth_status (Ctl        *c,
                      gboolean    powered,
                      guint       connected,
                      const gchar *message)
{
  const gchar *names_connected[] = {
    "bluetooth-active-symbolic", "bluetooth-symbolic", NULL
  };
  const gchar *names_idle[] = {
    "bluetooth-disconnected-symbolic", "bluetooth-symbolic", NULL
  };
  const gchar *names_off[] = {
    "bluetooth-disabled-symbolic", "bluetooth-symbolic", NULL
  };
  gchar *tooltip;

  if (!powered)
    tooltip = g_strdup ("Bluetooth is off");
  else if (connected == 1)
    tooltip = g_strdup ("Bluetooth: 1 device connected");
  else
    tooltip = g_strdup_printf ("Bluetooth: %u devices connected", connected);

  c->bluetooth_status_known = message == NULL;
  set_status_icon (c->bluetooth_image,
                   !powered ? names_off : connected ? names_connected : names_idle,
                   message ? message : tooltip);
  update_status_visibility (c);
  g_free (tooltip);
}

static void
set_battery_status (Ctl        *c,
                    gboolean    present,
                    gdouble     percentage,
                    guint       state,
                    const gchar *message)
{
  gchar *level_icon = NULL;
  gchar *level_plain = NULL;
  const gchar *fallback[] = { "battery-full-symbolic", "battery-full", NULL };
  const gchar *charging_fallback[] = {
    "battery-full-charging-symbolic", "battery-full-charging", NULL
  };
  const gchar *missing[] = { "battery-missing-symbolic",
                             "battery-full-symbolic", "battery-full", NULL };
  const gchar *names[5];
  const gchar *level;
  gboolean charging = state == 1;
  gboolean fully_charged = state == 4;

  if (present)
    {
      if (fully_charged)
        level = "full-charged";
      else if (percentage >= 80)
        level = "full";
      else if (percentage >= 50)
        level = "good";
      else if (percentage >= 20)
        level = "low";
      else if (percentage >= 10)
        level = "caution";
      else
        level = "empty";

      level_icon = g_strdup_printf ("battery-%s%s-symbolic", level,
                                    charging ? "-charging" : "");
      level_plain = g_strdup_printf ("battery-%s%s", level,
                                     charging ? "-charging" : "");
      names[0] = level_icon;
      names[1] = charging ? charging_fallback[0] : level_plain;
      names[2] = charging ? charging_fallback[1] : fallback[0];
      names[3] = fallback[1];
      names[4] = NULL;
    }

  if (!present)
    {
      gtk_label_set_text (GTK_LABEL (c->battery_percent_label), "");
      set_status_icon (c->battery_image, missing,
                       message ? message : "No battery detected");
    }
  else
    {
      gchar *percent_text = g_strdup_printf ("%.0f%%", percentage);
      gtk_label_set_text (GTK_LABEL (c->battery_percent_label), percent_text);
      g_free (percent_text);
      const gchar *state_text = charging ? " (charging)" :
                                fully_charged ? " (fully charged)" : "";
      gchar *tooltip = g_strdup_printf ("Battery: %.0f%%%s", percentage,
                                         state_text);
      set_status_icon (c->battery_image, names, message ? message : tooltip);
      g_free (tooltip);
    }

  c->battery_status_known = message == NULL;
  update_status_visibility (c);
  g_free (level_icon);
  g_free (level_plain);
}

static void
set_sound_status (Ctl *c,
                  const gchar *message)
{
  const gchar *muted[] = { "audio-volume-muted-symbolic", NULL };
  const gchar *low[] = { "audio-volume-low-symbolic", NULL };
  const gchar *medium[] = { "audio-volume-medium-symbolic", NULL };
  const gchar *high[] = { "audio-volume-high-symbolic", NULL };
  const gchar * const *names;
  gchar *tooltip;

  c->sound_status_known = message == NULL &&
                          c->sound_volume_known &&
                          c->sound_muted_known;
  if (!c->sound_volume_known || !c->sound_muted_known)
    {
      set_status_icon (c->sound_image, muted,
                       message ? message : "Loading audio status...");
      update_status_visibility (c);
      return;
    }

  if (c->sound_muted || c->sound_volume == 0)
    names = muted;
  else if (c->sound_volume <= 33)
    names = low;
  else if (c->sound_volume <= 66)
    names = medium;
  else
    names = high;

  tooltip = g_strdup_printf ("Volume: %u%%%s", c->sound_volume,
                             c->sound_muted ? " (muted)" : "");
  set_status_icon (c->sound_image, names, message ? message : tooltip);
  update_status_visibility (c);
  g_free (tooltip);
}

static gboolean
parse_sound_volume (const gchar *text,
                    guint       *volume)
{
  const gchar *percent = strchr (text, '%');
  const gchar *start;
  gchar *end = NULL;
  gdouble value;

  if (percent == NULL)
    return FALSE;
  start = percent;
  while (start > text &&
         (g_ascii_isdigit (start[-1]) || start[-1] == '.'))
    start--;
  if (start == percent)
    return FALSE;

  value = g_ascii_strtod (start, &end);
  if (end != percent)
    return FALSE;
  *volume = (guint) CLAMP (value, 0, 150);
  return TRUE;
}

static void
sound_query_done (GObject      *source,
                 GAsyncResult *result,
                 gpointer      user_data)
{
  StatusRequest *request = user_data;
  Ctl *c = request->ctl;
  GError *error = NULL;
  gchar *stdout_text = NULL;
  gchar *stderr_text = NULL;
  gboolean ok;

  ok = g_subprocess_communicate_utf8_finish (G_SUBPROCESS (source), result,
                                              &stdout_text, &stderr_text,
                                              &error);
  if (c->disposed)
    goto out;
  if (!ok || !g_subprocess_get_successful (G_SUBPROCESS (source)))
    {
      const gchar *message = error ? error->message :
                             (stderr_text && *stderr_text ? stderr_text :
                              "Could not read audio status");
      if (request->kind == STATUS_SOUND_VOLUME)
        c->sound_volume_known = FALSE;
      else
        c->sound_muted_known = FALSE;
      set_sound_status (c, message);
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        g_warning ("Could not read audio status: %s", message);
      goto out;
    }

  if (request->kind == STATUS_SOUND_VOLUME)
    c->sound_volume_known = parse_sound_volume (stdout_text,
                                                 &c->sound_volume);
  else
    {
      c->sound_muted = strstr (stdout_text, "Mute: yes") != NULL;
      c->sound_muted_known = strstr (stdout_text, "Mute: ") != NULL;
    }
  set_sound_status (c, NULL);

out:
  g_clear_error (&error);
  g_free (stdout_text);
  g_free (stderr_text);
  status_request_free (request);
}

static void
query_sound_status (Ctl       *c,
                    StatusKind kind)
{
  const gchar *command;
  GSubprocess *process;
  StatusRequest *request;
  GError *error = NULL;

  if (c->disposed || c->pactl == NULL)
    return;
  command = kind == STATUS_SOUND_VOLUME ? "get-sink-volume" : "get-sink-mute";
  process = g_subprocess_new (G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                              G_SUBPROCESS_FLAGS_STDERR_PIPE,
                              &error, c->pactl, command, "@DEFAULT_SINK@", NULL);
  if (process == NULL)
    {
      if (kind == STATUS_SOUND_VOLUME)
        c->sound_volume_known = FALSE;
      else
        c->sound_muted_known = FALSE;
      set_sound_status (c, error->message);
      g_warning ("Could not start pactl: %s", error->message);
      g_error_free (error);
      return;
    }

  request = g_new0 (StatusRequest, 1);
  request->ctl = ctl_ref (c);
  request->kind = kind;
  g_subprocess_communicate_utf8_async (process, NULL, c->cancel,
                                       sound_query_done, request);
  g_object_unref (process);
}

static void
sound_subscribe_next (Ctl *c);

static void
sound_subscribe_line (GObject      *source,
                      GAsyncResult *result,
                      gpointer      user_data)
{
  Ctl *c = user_data;
  GError *error = NULL;
  gsize length = 0;
  gchar *line = g_data_input_stream_read_line_finish (
      G_DATA_INPUT_STREAM (source), result, &length, &error);

  if (!c->disposed)
    {
      if (line && (strstr (line, " on sink ") ||
                   strstr (line, " on server ")))
        {
          query_sound_status (c, STATUS_SOUND_VOLUME);
          query_sound_status (c, STATUS_SOUND_MUTE);
        }
      else if (error &&
               !g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        {
          c->sound_volume_known = FALSE;
          c->sound_muted_known = FALSE;
          set_sound_status (c, error->message);
          g_warning ("pactl subscription stopped: %s", error->message);
        }
      else if (line == NULL)
        {
          c->sound_volume_known = FALSE;
          c->sound_muted_known = FALSE;
          set_sound_status (c, "Audio status monitor stopped");
        }

      if (line)
        sound_subscribe_next (c);
    }

  g_clear_error (&error);
  g_free (line);
  ctl_unref (c);
}

static void
sound_subscribe_next (Ctl *c)
{
  g_data_input_stream_read_line_async (c->pactl_stream, G_PRIORITY_DEFAULT,
                                       c->cancel, sound_subscribe_line,
                                       ctl_ref (c));
}

static void
start_sound_monitor (Ctl *c)
{
  GError *error = NULL;

  c->pactl = g_find_program_in_path ("pactl");
  if (c->pactl == NULL && g_file_test ("/usr/bin/pactl",
                                        G_FILE_TEST_IS_EXECUTABLE))
    c->pactl = g_strdup ("/usr/bin/pactl");
  if (c->pactl == NULL)
    {
      set_sound_status (c, "Install pactl to show audio status");
      return;
    }

  query_sound_status (c, STATUS_SOUND_VOLUME);
  query_sound_status (c, STATUS_SOUND_MUTE);
  c->pactl_subprocess = g_subprocess_new (
      G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE,
      &error, c->pactl, "subscribe", NULL);
  if (c->pactl_subprocess == NULL)
    {
      c->sound_volume_known = FALSE;
      c->sound_muted_known = FALSE;
      set_sound_status (c, error->message);
      g_warning ("Could not start pactl subscription: %s", error->message);
      g_error_free (error);
      return;
    }

  c->pactl_stream = g_data_input_stream_new (
      g_subprocess_get_stdout_pipe (c->pactl_subprocess));
  sound_subscribe_next (c);
}

typedef struct {
  Ctl    *ctl;
  guint   generation;
  gchar  *path;
} WifiRequest;

static WifiRequest *
wifi_request_new (Ctl *c,
                  guint generation)
{
  WifiRequest *request = g_new0 (WifiRequest, 1);
  request->ctl = ctl_ref (c);
  request->generation = generation;
  return request;
}

static void
wifi_request_free (WifiRequest *request)
{
  ctl_unref (request->ctl);
  g_free (request->path);
  g_free (request);
}

static void
wifi_strength_done (GObject      *source,
                    GAsyncResult *result,
                    gpointer      user_data)
{
  WifiRequest *request = user_data;
  Ctl *c = request->ctl;
  GError *error = NULL;
  GVariant *reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source),
                                                    result, &error);

  if (!c->disposed && request->generation == c->wifi_generation && reply)
    {
      GVariant *wrapped = g_variant_get_child_value (reply, 0);
      GVariant *value = g_variant_get_variant (wrapped);
      if (g_variant_is_of_type (value, G_VARIANT_TYPE_BYTE))
        {
          c->wifi_strength = g_variant_get_byte (value);
          c->wifi_strength_known = TRUE;
          g_free (c->wifi_access_point);
          c->wifi_access_point = g_strdup (request->path);
          set_wifi_status (c, c->wifi_enabled, c->wifi_connected, NULL);
        }
      g_variant_unref (value);
      g_variant_unref (wrapped);
    }

  g_clear_pointer (&reply, g_variant_unref);
  g_clear_error (&error);
  wifi_request_free (request);
}

static void
wifi_device_ap_done (GObject      *source,
                     GAsyncResult *result,
                     gpointer      user_data)
{
  WifiRequest *request = user_data;
  Ctl *c = request->ctl;
  GError *error = NULL;
  GVariant *reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source),
                                                    result, &error);

  if (!c->disposed && request->generation == c->wifi_generation && reply)
    {
      GVariant *wrapped = g_variant_get_child_value (reply, 0);
      GVariant *value = g_variant_get_variant (wrapped);
      if (g_variant_is_of_type (value, G_VARIANT_TYPE_OBJECT_PATH))
        {
          const gchar *path = g_variant_get_string (value, NULL);
          if (!g_str_equal (path, "/"))
            {
              g_free (request->path);
              request->path = g_strdup (path);
              g_dbus_connection_call (
                  c->system_bus, NM_NAME, path,
                  "org.freedesktop.DBus.Properties", "Get",
                  g_variant_new ("(ss)",
                      "org.freedesktop.NetworkManager.AccessPoint", "Strength"),
                  G_VARIANT_TYPE ("(v)"), G_DBUS_CALL_FLAGS_NONE, -1,
                  c->cancel, wifi_strength_done, request);
              request = NULL;
            }
        }
      g_variant_unref (value);
      g_variant_unref (wrapped);
    }

  g_clear_pointer (&reply, g_variant_unref);
  g_clear_error (&error);
  if (request)
    wifi_request_free (request);
}

static void
wifi_active_connection_done (GObject      *source,
                             GAsyncResult *result,
                             gpointer      user_data)
{
  WifiRequest *request = user_data;
  Ctl *c = request->ctl;
  GError *error = NULL;
  GVariant *reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source),
                                                    result, &error);

  if (!c->disposed && request->generation == c->wifi_generation && reply)
    {
      GVariant *properties = g_variant_get_child_value (reply, 0);
      GVariant *devices = g_variant_lookup_value (properties, "Devices",
                                                   G_VARIANT_TYPE ("ao"));
      if (devices)
        {
          gchar **paths = g_variant_dup_objv (devices, NULL);
          for (guint i = 0; paths[i] != NULL; i++)
            {
              WifiRequest *device_request = wifi_request_new (
                  c, request->generation);
              device_request->path = g_strdup (paths[i]);
              g_dbus_connection_call (
                  c->system_bus, NM_NAME, device_request->path,
                  "org.freedesktop.DBus.Properties", "Get",
                  g_variant_new ("(ss)",
                      "org.freedesktop.NetworkManager.Device.Wireless",
                      "ActiveAccessPoint"),
                  G_VARIANT_TYPE ("(v)"), G_DBUS_CALL_FLAGS_NONE, -1,
                  c->cancel, wifi_device_ap_done, device_request);
            }
          g_strfreev (paths);
          g_variant_unref (devices);
        }
      g_variant_unref (properties);
    }

  g_clear_pointer (&reply, g_variant_unref);
  g_clear_error (&error);
  wifi_request_free (request);
}

static void
query_wifi_strength (Ctl        *c,
                     const gchar *active_connection)
{
  WifiRequest *request;

  c->wifi_generation++;
  c->wifi_strength_known = FALSE;
  g_clear_pointer (&c->wifi_access_point, g_free);
  if (!c->wifi_enabled || !c->wifi_connected ||
      active_connection == NULL || g_str_equal (active_connection, "/"))
    {
      set_wifi_status (c, c->wifi_enabled, c->wifi_connected, NULL);
      return;
    }

  request = wifi_request_new (c, c->wifi_generation);
  g_dbus_connection_call (
      c->system_bus, NM_NAME, active_connection,
      "org.freedesktop.DBus.Properties", "GetAll",
      g_variant_new ("(s)", "org.freedesktop.NetworkManager.Connection.Active"),
      G_VARIANT_TYPE ("(a{sv})"), G_DBUS_CALL_FLAGS_NONE, -1, c->cancel,
      wifi_active_connection_done, request);
}

static void
wifi_detail_changed (GDBusConnection *connection,
                    const gchar     *sender_name,
                    const gchar     *object_path,
                    const gchar     *interface_name,
                    const gchar     *signal_name,
                    GVariant        *parameters,
                    gpointer         user_data)
{
  Ctl *c = user_data;
  GVariant *changed_interface;
  const gchar *interface;

  if (c->disposed)
    return;
  changed_interface = g_variant_get_child_value (parameters, 0);
  interface = g_variant_get_string (changed_interface, NULL);
  if (g_str_equal (interface,
                   "org.freedesktop.NetworkManager.Device.Wireless") ||
      (g_str_equal (interface,
                    "org.freedesktop.NetworkManager.AccessPoint") &&
       g_strcmp0 (object_path, c->wifi_access_point) == 0))
    query_status (c, STATUS_WIFI);
  g_variant_unref (changed_interface);
}

static void
status_name_owner_changed (GDBusConnection *connection,
                           const gchar     *sender_name,
                           const gchar     *object_path,
                           const gchar     *interface_name,
                           const gchar     *signal_name,
                           GVariant        *parameters,
                           gpointer         user_data)
{
  Ctl *c = user_data;
  const gchar *name, *old_owner, *new_owner;

  if (c->disposed)
    return;
  g_variant_get (parameters, "(&s&s&s)", &name, &old_owner, &new_owner);
  if (g_str_equal (name, NM_NAME))
    {
      if (*new_owner)
        query_status (c, STATUS_WIFI);
      else if (*old_owner)
        {
          c->wifi_enabled = FALSE;
          c->wifi_connected = FALSE;
          set_wifi_status (c, FALSE, FALSE, "NetworkManager is not running");
        }
    }
  else if (g_str_equal (name, BZ_NAME))
    {
      if (*new_owner)
        query_status (c, STATUS_BLUETOOTH);
      else if (*old_owner)
        set_bluetooth_status (c, FALSE, 0, "Bluetooth service is not running");
    }
  else if (g_str_equal (name, UPOWER_NAME))
    {
      if (*new_owner)
        query_status (c, STATUS_BATTERY);
      else if (*old_owner)
        {
          set_battery_status (c, FALSE, 0, 0, "UPower is not running");
        }
    }
}

static void
status_properties_changed (GDBusConnection *connection,
                           const gchar     *sender_name,
                           const gchar     *object_path,
                           const gchar     *interface_name,
                           const gchar     *signal_name,
                           GVariant        *parameters,
                           gpointer         user_data)
{
  Ctl *c = user_data;
  GVariant *changed;
  const gchar *changed_interface = NULL;

  if (c->disposed)
    return;
  changed = g_variant_get_child_value (parameters, 1);
  if (g_str_equal (interface_name, "org.freedesktop.DBus.Properties") &&
      g_str_equal (signal_name, "PropertiesChanged"))
    g_variant_get_child (parameters, 0, "&s", &changed_interface);

  if (g_strcmp0 (changed_interface, NM_IFACE) == 0)
    {
      gboolean enabled;
      const gchar *primary_type = NULL;
      gboolean has_enabled = g_variant_lookup (changed, "WirelessEnabled",
                                                "b", &enabled);
      gboolean has_primary = g_variant_lookup (changed, "PrimaryConnectionType",
                                                "&s", &primary_type);
      GVariant *primary_connection = g_variant_lookup_value (
          changed, "PrimaryConnection", G_VARIANT_TYPE_OBJECT_PATH);
      if (has_enabled)
        c->wifi_enabled = enabled;
      if (has_primary)
        c->wifi_connected = g_str_equal (primary_type, "802-11-wireless");
      if (has_enabled || has_primary || primary_connection)
        query_status (c, STATUS_WIFI);
      g_clear_pointer (&primary_connection, g_variant_unref);
    }
  else if (g_strcmp0 (changed_interface, UPOWER_DEVICE) == 0)
    {
      g_variant_lookup (changed, "Percentage", "d", &c->battery_percentage);
      g_variant_lookup (changed, "State", "u", &c->battery_state);
      g_variant_lookup (changed, "IsPresent", "b", &c->battery_present);
      set_battery_status (c, c->battery_present, c->battery_percentage,
                          c->battery_state, NULL);
    }
  else if (g_strcmp0 (changed_interface, BZ_ADAPTER) == 0 ||
           g_strcmp0 (changed_interface, BZ_DEVICE) == 0)
    query_status (c, STATUS_BLUETOOTH);
  else if (g_str_equal (interface_name, "org.freedesktop.DBus.ObjectManager"))
    query_status (c, STATUS_BLUETOOTH);
  g_variant_unref (changed);
}

static void
status_query_done (GObject      *source,
                   GAsyncResult *result,
                   gpointer      user_data)
{
  StatusRequest *request = user_data;
  Ctl *c = request->ctl;
  GError *error = NULL;
  GVariant *reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source),
                                                    result, &error);

  if (c->disposed)
    goto out;
  if (reply == NULL)
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        {
          if (request->kind == STATUS_WIFI)
            {
              g_warning ("Failed to query Wi-Fi status over D-Bus: %s",
                         error ? error->message : "unknown error");
              set_wifi_status (c, FALSE, FALSE,
                               "Unable to read Wi-Fi status");
            }
          else if (request->kind == STATUS_BATTERY)
            {
              g_warning ("Failed to query battery status over D-Bus: %s",
                         error ? error->message : "unknown error");
              set_battery_status (c, FALSE, 0, 0,
                                  "Unable to read battery status");
            }
          else
            {
              g_warning ("Failed to query Bluetooth status over D-Bus: %s",
                         error ? error->message : "unknown error");
              set_bluetooth_status (c, FALSE, 0,
                                    "Unable to read Bluetooth status");
            }
        }
      goto out;
    }

  if (request->kind == STATUS_WIFI)
    {
      GVariant *properties = g_variant_get_child_value (reply, 0);
      gboolean enabled = FALSE;
      const gchar *primary_type = NULL;
      const gchar *primary_connection = NULL;
      g_variant_lookup (properties, "WirelessEnabled", "b", &enabled);
      if (g_variant_lookup (properties, "PrimaryConnectionType", "&s",
                            &primary_type))
        c->wifi_connected = g_str_equal (primary_type, "802-11-wireless");
      g_variant_lookup (properties, "PrimaryConnection", "&o",
                        &primary_connection);
      c->wifi_enabled = enabled;
      query_wifi_strength (c, primary_connection);
      g_variant_unref (properties);
    }
  else if (request->kind == STATUS_BATTERY)
    {
      GVariant *properties = g_variant_get_child_value (reply, 0);
      gdouble percentage = 0;
      guint state = 0;
      gboolean present = TRUE;
      g_variant_lookup (properties, "Percentage", "d", &percentage);
      g_variant_lookup (properties, "State", "u", &state);
      g_variant_lookup (properties, "IsPresent", "b", &present);
      c->battery_percentage = percentage;
      c->battery_state = state;
      c->battery_present = present;
      set_battery_status (c, present, percentage, state, NULL);
      g_variant_unref (properties);
    }
  else
    {
      GVariant *objects = g_variant_get_child_value (reply, 0);
      GVariantIter iter;
      const gchar *path;
      GVariant *interfaces;
      gboolean powered = FALSE;
      guint connected = 0;

      g_variant_iter_init (&iter, objects);
      while (g_variant_iter_next (&iter, "{&o@a{sa{sv}}}", &path, &interfaces))
        {
          GVariant *adapter = g_variant_lookup_value (
              interfaces, BZ_ADAPTER, G_VARIANT_TYPE ("a{sv}"));
          GVariant *device = g_variant_lookup_value (
              interfaces, BZ_DEVICE, G_VARIANT_TYPE ("a{sv}"));
          if (adapter)
            {
              gboolean adapter_powered = FALSE;
              g_variant_lookup (adapter, "Powered", "b", &adapter_powered);
              powered |= adapter_powered;
              g_variant_unref (adapter);
            }
          if (device)
            {
              gboolean is_connected = FALSE;
              g_variant_lookup (device, "Connected", "b", &is_connected);
              connected += is_connected;
              g_variant_unref (device);
            }
          g_variant_unref (interfaces);
        }
      set_bluetooth_status (c, powered, connected, NULL);
      g_variant_unref (objects);
    }

out:
  g_clear_pointer (&reply, g_variant_unref);
  g_clear_error (&error);
  status_request_free (request);
}

static void
query_status (Ctl        *c,
              StatusKind  kind)
{
  const gchar *name, *path, *interface, *method_interface;
  const gchar *method = "GetAll";
  GVariant *parameters;
  StatusRequest *request;

  if (c->disposed || c->system_bus == NULL)
    return;
  switch (kind)
    {
    case STATUS_WIFI:
      name = NM_NAME;
      path = NM_PATH;
      interface = NM_IFACE;
      method_interface = "org.freedesktop.DBus.Properties";
      parameters = g_variant_new ("(s)", interface);
      break;
    case STATUS_BATTERY:
      name = UPOWER_NAME;
      path = UPOWER_PATH;
      interface = UPOWER_DEVICE;
      method_interface = "org.freedesktop.DBus.Properties";
      parameters = g_variant_new ("(s)", interface);
      break;
    case STATUS_BLUETOOTH:
      name = BZ_NAME;
      path = "/";
      interface = method_interface = "org.freedesktop.DBus.ObjectManager";
      method = "GetManagedObjects";
      parameters = NULL;
      break;
    default:
      return;
    }

  request = g_new0 (StatusRequest, 1);
  request->ctl = ctl_ref (c);
  request->kind = kind;
  g_dbus_connection_call (c->system_bus, name, path, method_interface, method,
                          parameters,
                          kind == STATUS_BLUETOOTH
                            ? G_VARIANT_TYPE ("(a{oa{sa{sv}}})")
                            : G_VARIANT_TYPE ("(a{sv})"),
                          G_DBUS_CALL_FLAGS_NONE, -1, c->cancel,
                          status_query_done, request);
}

static void
system_bus_ready (GObject      *source,
                  GAsyncResult *result,
                  gpointer      user_data)
{
  Ctl *c = user_data;
  GError *error = NULL;

  c->system_bus = g_bus_get_finish (result, &error);
  if (c->disposed)
    goto out;
  if (c->system_bus == NULL)
    {
      set_wifi_status (c, FALSE, FALSE, "Unable to connect to the system bus");
      set_bluetooth_status (c, FALSE, 0, "Unable to connect to the system bus");
      set_battery_status (c, FALSE, 0, 0, "Unable to connect to the system bus");
      g_warning ("Could not connect to system bus for panel status icons: %s",
                 error->message);
      goto out;
    }

  c->wifi_signal = g_dbus_connection_signal_subscribe (
      c->system_bus, NM_NAME, "org.freedesktop.DBus.Properties",
      "PropertiesChanged", NM_PATH, NM_IFACE, G_DBUS_SIGNAL_FLAGS_NONE,
      status_properties_changed, ctl_ref (c), (GDestroyNotify) ctl_unref);
  c->wifi_details_signal = g_dbus_connection_signal_subscribe (
      c->system_bus, NM_NAME, "org.freedesktop.DBus.Properties",
      "PropertiesChanged", NULL, NULL, G_DBUS_SIGNAL_FLAGS_NONE,
      wifi_detail_changed, ctl_ref (c), (GDestroyNotify) ctl_unref);
  c->bluetooth_signal = g_dbus_connection_signal_subscribe (
      c->system_bus, BZ_NAME, "org.freedesktop.DBus.Properties",
      "PropertiesChanged", NULL, BZ_ADAPTER, G_DBUS_SIGNAL_FLAGS_NONE,
      status_properties_changed, ctl_ref (c), (GDestroyNotify) ctl_unref);
  c->bluetooth_device_signal = g_dbus_connection_signal_subscribe (
      c->system_bus, BZ_NAME, "org.freedesktop.DBus.Properties",
      "PropertiesChanged", NULL, BZ_DEVICE, G_DBUS_SIGNAL_FLAGS_NONE,
      status_properties_changed, ctl_ref (c), (GDestroyNotify) ctl_unref);
  c->bluetooth_objects_signal = g_dbus_connection_signal_subscribe (
      c->system_bus, BZ_NAME, "org.freedesktop.DBus.ObjectManager",
      NULL, "/", NULL, G_DBUS_SIGNAL_FLAGS_NONE,
      status_properties_changed, ctl_ref (c), (GDestroyNotify) ctl_unref);
  c->battery_signal = g_dbus_connection_signal_subscribe (
      c->system_bus, UPOWER_NAME, "org.freedesktop.DBus.Properties",
      "PropertiesChanged", UPOWER_PATH, UPOWER_DEVICE, G_DBUS_SIGNAL_FLAGS_NONE,
      status_properties_changed, ctl_ref (c), (GDestroyNotify) ctl_unref);
  c->owner_signal = g_dbus_connection_signal_subscribe (
      c->system_bus, "org.freedesktop.DBus",
      "org.freedesktop.DBus", "NameOwnerChanged",
      "/org/freedesktop/DBus", NULL, G_DBUS_SIGNAL_FLAGS_NONE,
      status_name_owner_changed, ctl_ref (c), (GDestroyNotify) ctl_unref);
  query_status (c, STATUS_WIFI);
  query_status (c, STATUS_BLUETOOTH);
  query_status (c, STATUS_BATTERY);

out:
  g_clear_error (&error);
  ctl_unref (c);
}

static void
place_popup (Ctl *c)
{
  GtkWidget *win = GTK_WIDGET (cc_popup_window (c->popup));
  GtkRequisition min, nat;
  GdkMonitor *mon;
  GdkRectangle wa;
  gint x = 0, y = 0;

  gtk_widget_get_preferred_size (win, &min, &nat);
  xfce_panel_plugin_position_widget (c->plugin, win, c->button, &x, &y);

  /* keep the popup fully on the monitor the panel button is on */
  mon = gdk_display_get_monitor_at_window (gtk_widget_get_display (c->button),
                                           gtk_widget_get_window (c->button));
  if (mon)
    {
      gdk_monitor_get_workarea (mon, &wa);
      x = CLAMP (x, wa.x, MAX (wa.x, wa.x + wa.width - nat.width));
      y = CLAMP (y, wa.y, MAX (wa.y, wa.y + wa.height - nat.height));
    }
  gtk_window_move (GTK_WINDOW (win), x, y);
}

/* Capsule = the icons' own colour at PILL_ALPHA. The icons then switch to
 * black or white, whichever contrasts, so they stay readable on it. */
static void
set_panel_active (Ctl *c, gboolean active)
{
  GtkStyleContext *button = gtk_widget_get_style_context (c->button);

  /* drop the capsule first, so the colour read below is the normal one */
  gtk_style_context_remove_class (button, "cc-open");
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (c->button), FALSE);

  if (!active)
    return;

  GtkStyleContext *icon = gtk_widget_get_style_context (c->wifi_image);
  GdkRGBA fg;
  gtk_style_context_get_color (icon, gtk_style_context_get_state (icon), &fg);

  gdouble luma = 0.299 * fg.red + 0.587 * fg.green + 0.114 * fg.blue;
  const gchar *on_pill = luma > 0.55 ? "#1e1e1e" : "#ffffff";
  gchar alpha[G_ASCII_DTOSTR_BUF_SIZE];   /* CSS needs '.', not ',' */
  g_ascii_formatd (alpha, sizeof alpha, "%.2f", PILL_ALPHA);

  gchar *css = g_strdup_printf (
    "button.cc-panel.cc-open .cc-pill { background-color: rgba(%d,%d,%d,%s); }"
    "button.cc-panel.cc-open .cc-pill image,"
    "button.cc-panel.cc-open .cc-pill label {"
    "  color: %s; -gtk-icon-shadow: none; text-shadow: none; }",
    (int) (fg.red * 255 + 0.5), (int) (fg.green * 255 + 0.5),
    (int) (fg.blue * 255 + 0.5), alpha, on_pill);
  gtk_css_provider_load_from_data (c->pill_css, css, -1, NULL);
  g_free (css);

  gtk_style_context_add_class (button, "cc-open");
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (c->button), TRUE);
}

static void
on_popup_hide (GtkWidget *w, gpointer data)
{
  Ctl *c = data;
  c->hidden_at = g_get_monotonic_time ();
  set_panel_active (c, FALSE);
}

static void
toggle_popup (Ctl *c)
{
  GtkWidget *win;

  if (c->popup)
    {
      win = GTK_WIDGET (cc_popup_window (c->popup));
      if (gtk_widget_get_visible (win))
        {
          gtk_widget_hide (win);
          return;
        }
      /* A click on the button while the popup is open first takes focus
       * away (popup hides itself), then arrives here: treat as "close". */
      if (g_get_monotonic_time () - c->hidden_at < REOPEN_GUARD_US)
        return;
    }
  else
    {
      /* Lazy init: nothing touches D-Bus until the user opens the popup. */
      c->manager = cc_manager_new ();
      cc_register_default_services (c->manager);
      cc_manager_start (c->manager);
      c->popup = cc_popup_new (c->manager, popup_settings_requested, c);
      win = GTK_WIDGET (cc_popup_window (c->popup));
      g_signal_connect (win, "hide", G_CALLBACK (on_popup_hide), c);
    }

  set_panel_active (c, TRUE);
  place_popup (c);
  gtk_widget_show (win);
  place_popup (c);   /* some WMs ignore the move before the first map */
  gtk_window_present_with_time (GTK_WINDOW (win), gtk_get_current_event_time ());
}

static gboolean
on_button_press (GtkWidget *w, GdkEventButton *ev, gpointer data)
{
  if (ev->button != 1)
    return FALSE;   /* let the panel handle right-click / middle-click */
  toggle_popup (data);
  return TRUE;
}

static void
on_button_activate (GtkWidget *w, gpointer data)
{
  toggle_popup (data);   /* keyboard activation */
}

static gboolean
on_remote_event (XfcePanelPlugin *plugin,
                 const gchar     *name,
                 const GValue    *value,
                 gpointer         data)
{
  Ctl *c = data;
  (void) plugin;
  (void) value;

  if (g_strcmp0 (name, "open") == 0)
    {
      GtkWidget *win = c->popup ? GTK_WIDGET (cc_popup_window (c->popup)) : NULL;
      if (win && gtk_widget_get_visible (win))
        gtk_window_present (GTK_WINDOW (win));
      else
        {
          c->hidden_at = 0;
          toggle_popup (c);
        }
      return TRUE;
    }
  if (g_strcmp0 (name, "toggle") == 0)
    {
      toggle_popup (c);
      return TRUE;
    }

  return FALSE;
}

static const gchar *visibility_names[] = { "autoshow", "always", "hidden" };
static const gchar *icon_names[] = { "wifi", "bluetooth", "sound", "battery" };
static const gchar *icon_labels[] = { "Wi-Fi", "Bluetooth", "Sound", "Battery" };

static void
on_settings_dialog_response (GtkDialog *dialog, gint response, gpointer data)
{
  if (response == GTK_RESPONSE_CLOSE || response == GTK_RESPONSE_DELETE_EVENT)
    gtk_widget_destroy (GTK_WIDGET (dialog));
}

static void
on_settings_dialog_destroy (GtkWidget *dialog, gpointer data)
{
  Ctl *c = data;
  (void) dialog;
  c->settings_dialog = NULL;
  xfce_panel_plugin_unblock_menu (c->plugin);
}

static void
on_visibility_changed (GtkComboBox *combo, gpointer data)
{
  Ctl *c = data;
  guint index = GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (combo), "icon-index"));
  gint active = gtk_combo_box_get_active (combo);
  gchar *property;

  if (active < VISIBILITY_AUTOSHOW || active > VISIBILITY_HIDDEN)
    return;
  c->visibility[index] = active;
  property = g_strdup_printf ("/plugins/plugin-%d/%s-visibility",
                              xfce_panel_plugin_get_unique_id (c->plugin),
                              icon_names[index]);
  if (c->settings)
    xfconf_channel_set_string (c->settings, property, visibility_names[active]);
  g_free (property);
  update_status_visibility (c);
}

static void
on_battery_percent_toggled (GtkToggleButton *button, gpointer data)
{
  Ctl *c = data;
  gchar *property = g_strdup_printf ("/plugins/plugin-%d/battery-percent",
                                     xfce_panel_plugin_get_unique_id (c->plugin));
  c->show_battery_percent = gtk_toggle_button_get_active (button);
  if (c->settings)
    xfconf_channel_set_bool (c->settings, property, c->show_battery_percent);
  g_free (property);
  update_status_visibility (c);
}

static void
on_volume_keys_toggled (GtkToggleButton *button, gpointer data)
{
  Ctl *c = data;
  gchar *property = g_strdup_printf ("/plugins/plugin-%d/volume-keys",
                                     xfce_panel_plugin_get_unique_id (c->plugin));
  c->volume_keys_enabled = gtk_toggle_button_get_active (button);
  if (c->settings)
    xfconf_channel_set_bool (c->settings, property, c->volume_keys_enabled);
#ifdef HAVE_KEYBINDER
  set_volume_key_bindings (c, c->volume_keys_enabled);
#endif
  g_free (property);
}

static void
on_configure_plugin (XfcePanelPlugin *plugin, Ctl *c)
{
  GtkWidget *dialog, *content, *grid;
  (void) plugin;

  if (c->settings_dialog)
    {
      gtk_window_present (GTK_WINDOW (c->settings_dialog));
      return;
    }

  xfce_panel_plugin_block_menu (c->plugin);
  dialog = xfce_titled_dialog_new_with_mixed_buttons (
      "Control Center Applet Settings",
      GTK_WINDOW (gtk_widget_get_toplevel (GTK_WIDGET (c->plugin))),
      GTK_DIALOG_DESTROY_WITH_PARENT,
      "window-close-symbolic", "_Close", GTK_RESPONSE_CLOSE, NULL);
  c->settings_dialog = dialog;
  gtk_window_set_position (GTK_WINDOW (dialog), GTK_WIN_POS_CENTER);
  gtk_window_set_icon_name (GTK_WINDOW (dialog), "emblem-system-symbolic");
  gtk_window_set_resizable (GTK_WINDOW (dialog), FALSE);
  content = gtk_dialog_get_content_area (GTK_DIALOG (dialog));
  gtk_container_set_border_width (GTK_CONTAINER (content), 12);
  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), 8);
  gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
  gtk_container_add (GTK_CONTAINER (content), grid);

  for (guint i = 0; i < G_N_ELEMENTS (icon_names); i++)
    {
      GtkWidget *label = gtk_label_new (icon_labels[i]);
      GtkWidget *combo = gtk_combo_box_text_new ();
      gchar *property = g_strdup_printf ("/plugins/plugin-%d/%s-visibility",
                                         xfce_panel_plugin_get_unique_id (c->plugin),
                                         icon_names[i]);
      const gchar *saved = c->settings ?
        xfconf_channel_get_string (c->settings, property, "autoshow") : "autoshow";
      for (guint j = 0; j < G_N_ELEMENTS (visibility_names); j++)
        gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (combo),
                                       j == 0 ? "Autoshow" : j == 1 ? "Always show" : "Hidden");
      for (guint j = 0; j < G_N_ELEMENTS (visibility_names); j++)
        if (g_strcmp0 (saved, visibility_names[j]) == 0)
          c->visibility[i] = j;
      gtk_combo_box_set_active (GTK_COMBO_BOX (combo), c->visibility[i]);
      g_object_set_data (G_OBJECT (combo), "icon-index", GUINT_TO_POINTER (i));
      g_signal_connect (combo, "changed", G_CALLBACK (on_visibility_changed), c);
      gtk_widget_set_halign (label, GTK_ALIGN_START);
      gtk_grid_attach (GTK_GRID (grid), label, 0, i, 1, 1);
      gtk_grid_attach (GTK_GRID (grid), combo, 1, i, 1, 1);
      g_free (property);
    }

  {
    GtkWidget *keys = gtk_check_button_new_with_label (
        "Handle keyboard volume and brightness keys globally");
    gchar *property = g_strdup_printf ("/plugins/plugin-%d/volume-keys",
                                       xfce_panel_plugin_get_unique_id (c->plugin));
    gboolean enabled = c->settings ?
      xfconf_channel_get_bool (c->settings, property, TRUE) : TRUE;
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (keys), enabled);
#ifndef HAVE_KEYBINDER
    gtk_widget_set_sensitive (keys, FALSE);
    gtk_widget_set_tooltip_text (keys, "Install libkeybinder-3.0-dev and rebuild to enable global volume keys");
#endif
    g_signal_connect (keys, "toggled", G_CALLBACK (on_volume_keys_toggled), c);
    gtk_grid_attach (GTK_GRID (grid), keys, 0, G_N_ELEMENTS (icon_names), 2, 1);
    g_free (property);
  }

  {
    GtkWidget *battery_percent = gtk_check_button_new_with_label (
        "Show battery percentage in panel");
    gchar *property = g_strdup_printf ("/plugins/plugin-%d/battery-percent",
                                       xfce_panel_plugin_get_unique_id (c->plugin));
    gboolean enabled = c->settings ?
      xfconf_channel_get_bool (c->settings, property, TRUE) : TRUE;
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (battery_percent), enabled);
    g_signal_connect (battery_percent, "toggled",
                      G_CALLBACK (on_battery_percent_toggled), c);
    gtk_grid_attach (GTK_GRID (grid), battery_percent, 0,
                     G_N_ELEMENTS (icon_names) + 1, 2, 1);
    g_free (property);
  }

  g_signal_connect (dialog, "response", G_CALLBACK (on_settings_dialog_response), c);
  g_signal_connect (dialog, "destroy", G_CALLBACK (on_settings_dialog_destroy), c);
  gtk_widget_show_all (dialog);
}

static void
popup_settings_requested (gpointer data)
{
  gchar *argv[] = { "xfce4-settings-manager", NULL };
  GError *error = NULL;
  (void) data;

  if (!g_spawn_async (NULL, argv, NULL, G_SPAWN_SEARCH_PATH,
                      NULL, NULL, NULL, &error))
    {
      g_warning ("Could not open XFCE System Settings: %s", error->message);
      g_error_free (error);
    }
}

/* Shape and idle tint of the cluster; set_panel_active() adds the rest. */
static void
setup_pill_css (Ctl *c)
{
  GtkCssProvider *shape = gtk_css_provider_new ();
  gchar idle[G_ASCII_DTOSTR_BUF_SIZE];
  g_ascii_formatd (idle, sizeof idle, "%.2f", PILL_IDLE_ALPHA);
  gchar *css = g_strdup_printf (
    ".cc-pill { padding: %dpx %dpx; border-radius: 999px;"
    "  background-color: alpha(currentColor, %s); }"
    /* the capsule replaces the theme's square "checked" background */
    "button.cc-panel.cc-open { background: none; border-color: transparent;"
    "  box-shadow: none; }", PILL_PAD_Y, PILL_PAD_X, idle);
  GdkScreen *screen = gdk_screen_get_default ();

  gtk_css_provider_load_from_data (shape, css, -1, NULL);
  gtk_style_context_add_provider_for_screen (screen, GTK_STYLE_PROVIDER (shape),
      GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
  c->pill_css = gtk_css_provider_new ();
  gtk_style_context_add_provider_for_screen (screen,
      GTK_STYLE_PROVIDER (c->pill_css),
      GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 2);
  g_object_unref (shape);   /* the screen keeps its own reference */
  g_free (css);
}

static void
set_icon_sizes (Ctl *c)
{
  gint icon = xfce_panel_plugin_get_icon_size (c->plugin);

  gtk_image_set_pixel_size (GTK_IMAGE (c->wifi_image), icon);
  gtk_image_set_pixel_size (GTK_IMAGE (c->bluetooth_image), icon);
  gtk_image_set_pixel_size (GTK_IMAGE (c->sound_image), icon);
  gtk_image_set_pixel_size (GTK_IMAGE (c->gear_image), icon);
}

static gboolean
on_size_changed (XfcePanelPlugin *plugin, gint size, gpointer data)
{
  Ctl *c = data;
  set_icon_sizes (c);
  update_panel_width (c);
  return TRUE;
}

static void
on_free_data (XfcePanelPlugin *plugin, gpointer data)
{
  Ctl *c = data;
  c->disposed = TRUE;
#ifdef HAVE_KEYBINDER
  set_volume_key_bindings (c, FALSE);
#endif
  g_cancellable_cancel (c->cancel);
  if (c->pactl_subprocess)
    g_subprocess_force_exit (c->pactl_subprocess);
  g_clear_object (&c->pactl_stream);
  g_clear_object (&c->pactl_subprocess);
  if (c->system_bus)
    {
      if (c->wifi_signal)
        g_dbus_connection_signal_unsubscribe (c->system_bus, c->wifi_signal);
      if (c->wifi_details_signal)
        g_dbus_connection_signal_unsubscribe (c->system_bus,
                                                c->wifi_details_signal);
      if (c->bluetooth_signal)
        g_dbus_connection_signal_unsubscribe (c->system_bus,
                                                c->bluetooth_signal);
      if (c->bluetooth_device_signal)
        g_dbus_connection_signal_unsubscribe (c->system_bus,
                                                c->bluetooth_device_signal);
      if (c->bluetooth_objects_signal)
        g_dbus_connection_signal_unsubscribe (c->system_bus,
                                                c->bluetooth_objects_signal);
      if (c->battery_signal)
        g_dbus_connection_signal_unsubscribe (c->system_bus, c->battery_signal);
      if (c->owner_signal)
        g_dbus_connection_signal_unsubscribe (c->system_bus, c->owner_signal);
    }
  g_clear_object (&c->session_bus);
  if (c->popup)
    {
      GtkWidget *win = GTK_WIDGET (cc_popup_window (c->popup));
      g_signal_handlers_disconnect_by_data (win, c);
      cc_popup_free (c->popup);   /* tiles unhook from services first */
    }
  if (c->pill_css)
    gtk_style_context_remove_provider_for_screen (gdk_screen_get_default (),
        GTK_STYLE_PROVIDER (c->pill_css));
  g_clear_object (&c->pill_css);
  if (c->settings_dialog)
    gtk_widget_destroy (c->settings_dialog);
  g_clear_object (&c->settings);
  cc_manager_free (c->manager);   /* cancels D-Bus calls, drops watches */
  ctl_unref (c);
}

static void
construct (XfcePanelPlugin *plugin)
{
  Ctl *c = g_new0 (Ctl, 1);

  c->refs = 1;
  cc_log_init ();
  c->plugin = plugin;
  c->cancel = g_cancellable_new ();
  if (xfconf_init (NULL))
    c->settings = xfconf_channel_get (SETTINGS_CHANNEL);
  {
    gchar *property = g_strdup_printf ("/plugins/plugin-%d/volume-keys",
                                       xfce_panel_plugin_get_unique_id (plugin));
    c->volume_keys_enabled = c->settings ?
      xfconf_channel_get_bool (c->settings, property, TRUE) : TRUE;
    g_free (property);
  }
  {
    gchar *property = g_strdup_printf ("/plugins/plugin-%d/battery-percent",
                                       xfce_panel_plugin_get_unique_id (plugin));
    c->show_battery_percent = c->settings ?
      xfconf_channel_get_bool (c->settings, property, TRUE) : TRUE;
    g_free (property);
  }
  for (guint i = 0; i < G_N_ELEMENTS (icon_names); i++)
    {
      gchar *property = g_strdup_printf ("/plugins/plugin-%d/%s-visibility",
                                         xfce_panel_plugin_get_unique_id (plugin),
                                         icon_names[i]);
      const gchar *saved = c->settings ?
        xfconf_channel_get_string (c->settings, property, "autoshow") : "autoshow";
      for (guint j = 0; j < G_N_ELEMENTS (visibility_names); j++)
        if (g_strcmp0 (saved, visibility_names[j]) == 0)
          c->visibility[i] = j;
      g_free (property);
    }
  c->button = xfce_panel_create_toggle_button ();
  gtk_widget_set_tooltip_text (c->button, "Control Center");

  c->pill = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, ICON_SPACING);
  gtk_widget_set_halign (c->pill, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (c->pill, GTK_ALIGN_CENTER);
  gtk_style_context_add_class (gtk_widget_get_style_context (c->pill), "cc-pill");
  gtk_style_context_add_class (gtk_widget_get_style_context (c->button), "cc-panel");
  setup_pill_css (c);
  c->wifi_image = gtk_image_new_from_icon_name ("network-wireless-symbolic",
                                                 GTK_ICON_SIZE_BUTTON);
  c->bluetooth_image = gtk_image_new_from_icon_name ("bluetooth-symbolic",
                                                      GTK_ICON_SIZE_BUTTON);
  c->sound_image = gtk_image_new_from_icon_name ("audio-volume-high-symbolic",
                                                  GTK_ICON_SIZE_BUTTON);
  c->battery_image = gtk_image_new_from_icon_name ("battery-full-symbolic",
                                                    GTK_ICON_SIZE_BUTTON);
  c->gear_image = gtk_image_new_from_icon_name ("emblem-system-symbolic",
                                                 GTK_ICON_SIZE_BUTTON);
  gtk_widget_set_tooltip_text (c->gear_image, "Status unavailable");
  c->battery_item = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 3);
  c->battery_percent_label = gtk_label_new ("");
  gtk_box_pack_start (GTK_BOX (c->battery_item), c->battery_image,
                      FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (c->battery_item), c->battery_percent_label,
                      FALSE, FALSE, 0);
  gtk_widget_set_tooltip_text (c->battery_image, "Battery status");
  gtk_widget_set_tooltip_text (c->wifi_image, "Wi-Fi status");
  gtk_widget_set_tooltip_text (c->bluetooth_image, "Bluetooth status");
  gtk_widget_set_tooltip_text (c->sound_image, "Audio status");
  GtkWidget *cluster[] = { c->wifi_image, c->bluetooth_image, c->sound_image,
                           c->battery_item, c->gear_image };
  for (guint i = 0; i < G_N_ELEMENTS (cluster); i++)
    gtk_box_pack_start (GTK_BOX (c->pill), cluster[i], FALSE, FALSE, 0);
  gtk_container_add (GTK_CONTAINER (c->button), c->pill);
  gtk_container_add (GTK_CONTAINER (plugin), c->button);
  xfce_panel_plugin_add_action_widget (plugin, c->button);
  xfce_panel_plugin_set_small (plugin, FALSE);
  xfce_panel_plugin_menu_show_configure (plugin);

  set_icon_sizes (c);
  update_panel_width (c);

  g_signal_connect (c->button, "button-press-event", G_CALLBACK (on_button_press), c);
  g_signal_connect (c->button, "activate", G_CALLBACK (on_button_activate), c);
  g_signal_connect (plugin, "size-changed", G_CALLBACK (on_size_changed), c);
  g_signal_connect (plugin, "configure-plugin", G_CALLBACK (on_configure_plugin), c);
  g_signal_connect (plugin, "remote-event", G_CALLBACK (on_remote_event), c);
  g_signal_connect (plugin, "free-data", G_CALLBACK (on_free_data), c);

  gtk_widget_show_all (GTK_WIDGET (plugin));
  update_status_visibility (c);
  start_sound_monitor (c);
#ifdef HAVE_KEYBINDER
  load_brightness_key_support (c);
  set_volume_key_bindings (c, c->volume_keys_enabled);
#endif
  g_bus_get (G_BUS_TYPE_SYSTEM, c->cancel, system_bus_ready, ctl_ref (c));
}

XFCE_PANEL_PLUGIN_REGISTER (construct);
