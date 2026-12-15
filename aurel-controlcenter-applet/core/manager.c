#include "core/manager.h"

struct _CcManager {
  GPtrArray *services;
  gboolean   started;
};

CcManager *
cc_manager_new (void)
{
  CcManager *m = g_new0 (CcManager, 1);
  m->services = g_ptr_array_new_with_free_func ((GDestroyNotify) cc_service_free);
  return m;
}

void
cc_manager_add (CcManager *m, CcService *service)
{
  g_ptr_array_add (m->services, service);
  if (m->started && service->start)
    service->start (service);
}

GPtrArray *
cc_manager_services (CcManager *m)
{
  return m->services;
}

void
cc_manager_start (CcManager *m)
{
  if (m->started)
    return;
  m->started = TRUE;
  for (guint i = 0; i < m->services->len; i++)
    {
      CcService *s = g_ptr_array_index (m->services, i);
      if (s->start)
        s->start (s);
    }
}

void
cc_manager_free (CcManager *m)
{
  if (m == NULL)
    return;
  g_ptr_array_free (m->services, TRUE);
  g_free (m);
}
