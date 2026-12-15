#include "core/service.h"

static void
notify (CcService *s)
{
  if (s->changed_cb)
    s->changed_cb (s, s->changed_data);
}

void
cc_service_update (CcService *s, CcAvailability avail, gboolean enabled,
                   const gchar *reason)
{
  gboolean changed = FALSE;

  if (s->availability != avail) { s->availability = avail; changed = TRUE; }
  if (s->enabled != enabled)    { s->enabled = enabled;    changed = TRUE; }
  if (g_strcmp0 (s->reason, reason) != 0)
    {
      g_free (s->reason);
      s->reason = g_strdup (reason);
      changed = TRUE;
    }
  if (changed)
    notify (s);
}

void
cc_service_set_busy (CcService *s, gboolean busy)
{
  if (s->busy == busy)
    return;
  s->busy = busy;
  notify (s);
}

void
cc_service_set_error (CcService *s, const gchar *error)
{
  if (g_strcmp0 (s->error, error) == 0)
    return;
  g_free (s->error);
  s->error = g_strdup (error);
  notify (s);
}

void
cc_service_set_detail (CcService *s, const gchar *detail)
{
  if (g_strcmp0 (s->detail, detail) == 0)
    return;
  g_free (s->detail);
  s->detail = g_strdup (detail);
  notify (s);
}

void
cc_service_free (CcService *s)
{
  if (s == NULL)
    return;
  s->changed_cb = NULL;
  if (s->finalize)
    s->finalize (s);
  g_free (s->reason);
  g_free (s->error);
  g_free (s->detail);
  g_free (s);
}
