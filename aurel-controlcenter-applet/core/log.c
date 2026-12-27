/* File: ~/.cache/xfce4-controlcenter-applet/error.log
 * Rotated to error.log.1 once it reaches 512 KiB. Messages still go to the
 * default GLib handler (stderr / journal) as before. */
#include "core/log.h"

#include <glib/gstdio.h>
#include <stdio.h>

#define LOG_MAX_BYTES (512 * 1024)

static void
write_to_file (const gchar *domain, GLogLevelFlags level,
               const gchar *message, gpointer data)
{
  gchar *dir = g_build_filename (g_get_user_cache_dir (),
                                 "xfce4-controlcenter-applet", NULL);
  gchar *path = g_build_filename (dir, "error.log", NULL);
  GStatBuf st;

  if (g_mkdir_with_parents (dir, 0700) == 0)
    {
      FILE *f;

      if (g_stat (path, &st) == 0 && st.st_size >= LOG_MAX_BYTES)
        {
          gchar *old = g_strconcat (path, ".1", NULL);
          g_rename (path, old);
          g_free (old);
        }

      f = g_fopen (path, "a");
      if (f != NULL)
        {
          GDateTime *now = g_date_time_new_now_local ();
          gchar *stamp = g_date_time_format (now, "%Y-%m-%d %H:%M:%S");

          fprintf (f, "%s %s %s\n", stamp,
                   (level & G_LOG_LEVEL_CRITICAL) ? "CRITICAL" : "WARNING",
                   message);
          fclose (f);
          g_free (stamp);
          g_date_time_unref (now);
        }
    }

  g_free (path);
  g_free (dir);
  g_log_default_handler (domain, level, message, data);
}

void
cc_log_init (void)
{
  static gsize done = 0;

  if (g_once_init_enter (&done))
    {
      g_log_set_handler (G_LOG_DOMAIN,
                         G_LOG_LEVEL_WARNING | G_LOG_LEVEL_CRITICAL,
                         write_to_file, NULL);
      g_once_init_leave (&done, 1);
    }
}
