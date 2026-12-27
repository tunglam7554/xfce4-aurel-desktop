/* Night Light via an installed colour-temperature tool, detected at runtime:
 * gammastep or redshift (X11, RandR gamma ramps). Nothing GNOME specific.
 *
 *   on : <tool> -P -O 4500   (one-shot: set 4500K, tool exits, ramp persists)
 *   off: <tool> -x           (reset gamma)
 *
 * Neither tool offers a query API for the active one-shot ramp, so the state
 * is remembered in $XDG_RUNTIME_DIR (cleared on logout/reboot, like the ramp).
 * Changes made behind our back by other programs are therefore not seen. */
#include "services/services.h"
#include <gio/gio.h>
#include <glib/gstdio.h>

#define NIGHT_TEMP "4500"

typedef struct {
  GCancellable *cancel;
  gchar        *bin;
  gchar        *state_file;
  GSubprocess  *proc;
} Priv;

static void
proc_done (GObject *src, GAsyncResult *res, gpointer data)
{
  GError *err = NULL;
  gboolean ok = g_subprocess_wait_check_finish (G_SUBPROCESS (src), res, &err);
  CcService *s;
  Priv *p;

  if (err && g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    {
      g_error_free (err);
      return;
    }
  s = data;
  p = s->priv;
  g_clear_object (&p->proc);
  cc_service_set_busy (s, FALSE);

  if (ok)
    {
      gboolean now_on = !s->enabled;
      if (now_on)
        g_file_set_contents (p->state_file, "1", 1, NULL);
      else
        g_unlink (p->state_file);
      cc_service_update (s, CC_AVAIL_AVAILABLE, now_on, NULL);
    }
  else
    {
      cc_service_set_error (s, err ? err->message : "Command failed");
      g_warning ("Night Light toggle failed: %s", err ? err->message : "?");
      g_clear_error (&err);
    }
}

static void
nl_toggle (CcService *s)
{
  Priv *p = s->priv;
  GError *err = NULL;

  if (s->busy || s->availability != CC_AVAIL_AVAILABLE)
    return;

  cc_service_set_error (s, NULL);
  if (s->enabled)
    p->proc = g_subprocess_new (G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_SILENCE,
                                &err, p->bin, "-x", NULL);
  else
    p->proc = g_subprocess_new (G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_SILENCE,
                                &err, p->bin, "-P", "-O", NIGHT_TEMP, NULL);
  if (!p->proc)
    {
      cc_service_set_error (s, err->message);
      g_warning ("Night Light toggle failed: %s", err->message);
      g_error_free (err);
      return;
    }
  cc_service_set_busy (s, TRUE);
  g_subprocess_wait_check_async (p->proc, p->cancel, proc_done, s);
}

static void
nl_start (CcService *s)
{
  Priv *p = s->priv;
  const gchar *session = g_getenv ("XDG_SESSION_TYPE");
  const gchar *runtime = g_get_user_runtime_dir ();

  if (g_strcmp0 (session, "wayland") == 0)
    {
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE,
                         "Night Light is only supported on X11 sessions");
      return;
    }
  p->bin = g_find_program_in_path ("gammastep");
  if (!p->bin)
    p->bin = g_find_program_in_path ("redshift");
  if (!p->bin)
    {
      cc_service_update (s, CC_AVAIL_UNAVAILABLE, FALSE,
                         "Install redshift or gammastep to enable Night Light");
      return;
    }
  p->state_file = g_build_filename (runtime, "xfce4-controlcenter-nightlight", NULL);
  cc_service_update (s, CC_AVAIL_AVAILABLE,
                     g_file_test (p->state_file, G_FILE_TEST_EXISTS), NULL);
}

static void
nl_finalize (CcService *s)
{
  Priv *p = s->priv;
  g_cancellable_cancel (p->cancel);
  g_clear_object (&p->proc);
  g_object_unref (p->cancel);
  g_free (p->bin);
  g_free (p->state_file);
  g_free (p);
}

CcService *
cc_nightlight_service_new (void)
{
  CcService *s = g_new0 (CcService, 1);
  Priv *p = g_new0 (Priv, 1);
  p->cancel = g_cancellable_new ();
  s->priv = p;
  s->id = "nightlight";
  s->label = "Night Light";
  s->icon_on = "night-light-symbolic";
  s->icon_off = "night-light-disabled-symbolic";
  s->start = nl_start;
  s->toggle = nl_toggle;
  s->finalize = nl_finalize;
  return s;
}
