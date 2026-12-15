/* Headless check of the real services: prints every state change.
 * usage: services-test [seconds]  (toggles wifi at 1s, bluetooth at 2s) */
#include <gio/gio.h>
#include "core/manager.h"
#include "services/services.h"

static GMainLoop *loop;
static void changed (CcService *s, gpointer d)
{
  g_print ("[%s] avail=%d enabled=%d busy=%d reason=%s error=%s\n", s->id, s->availability,
           s->enabled, s->busy, s->reason ? s->reason : "-", s->error ? s->error : "-");
}
static gboolean do_toggle (gpointer d) { CcService *s = d; g_print ("-> toggle %s\n", s->id); s->toggle (s); return FALSE; }
static gboolean quit (gpointer d) { g_main_loop_quit (loop); return FALSE; }

int main (int argc, char **argv)
{
  CcManager *m = cc_manager_new ();
  cc_register_default_services (m);
  GPtrArray *a = cc_manager_services (m);
  for (guint i = 0; i < a->len; i++) { CcService *s = g_ptr_array_index (a, i); s->changed_cb = changed; }
  cc_manager_start (m);
  /* optional arg: toggle only that service id (default: wifi, bluetooth) */
  for (guint i = 0; i < a->len; i++) {
    CcService *s = g_ptr_array_index (a, i);
    if (argc > 1 ? g_str_equal (s->id, argv[1]) : i < 2)
      g_timeout_add (argc > 1 ? 1500 : 1000 + 1000 * i, do_toggle, s);
  }
  g_timeout_add (3500, quit, NULL);
  loop = g_main_loop_new (NULL, FALSE);
  g_main_loop_run (loop);
  cc_manager_free (m);
  g_print ("clean shutdown ok\n");
  return 0;
}
