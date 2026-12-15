#include "tests/mock-service.h"

static gboolean
finish (gpointer data)
{
  CcService *s = data;
  cc_service_set_busy (s, FALSE);
  cc_service_update (s, CC_AVAIL_AVAILABLE, !s->enabled, NULL);
  return G_SOURCE_REMOVE;
}

static void mock_toggle (CcService *s)
{
  cc_service_set_busy (s, TRUE);
  g_timeout_add (800, finish, s);
}

static void mock_start (CcService *s)
{
  gboolean avail = GPOINTER_TO_INT (s->priv) != 0;
  cc_service_update (s, avail ? CC_AVAIL_AVAILABLE : CC_AVAIL_UNAVAILABLE,
                     s->enabled, avail ? NULL : "Not supported (mock)");
}

CcService *
mock_service_new (const gchar *label, const gchar *on, const gchar *off,
                  gboolean initially_on, gboolean available)
{
  CcService *s = g_new0 (CcService, 1);
  s->label = label; s->icon_on = on; s->icon_off = off;
  s->enabled = initially_on;
  s->priv = GINT_TO_POINTER (available);
  s->start = mock_start;
  s->toggle = mock_toggle;
  return s;
}
