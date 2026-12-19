#include "status_backends.h"
#include <pulse/pulseaudio.h>
#include <pulse/glib-mainloop.h>

typedef struct {
    pa_glib_mainloop *ml;
    pa_context       *ctx;
    gboolean          autospawn;
    StatusIconCb      cb;
    gpointer          ud;
    guint             retry_id;
} Vol;

static void vol_connect(Vol *v);

static void sink_info_cb(pa_context *c, const pa_sink_info *i, int eol, void *ud)
{
    (void)c;
    Vol *v = ud;
    if (eol || !i) return;
    int pct = (int)((double)pa_cvolume_avg(&i->volume) * 100.0 / PA_VOLUME_NORM + 0.5);
    const char *icon = (i->mute || pct == 0) ? "audio-volume-muted-symbolic"
                     : pct < 34              ? "audio-volume-low-symbolic"
                     : pct < 67              ? "audio-volume-medium-symbolic"
                                             : "audio-volume-high-symbolic";
    v->cb(icon, v->ud);
}

static void server_info_cb(pa_context *c, const pa_server_info *i, void *ud)
{
    Vol *v = ud;
    if (!i || !i->default_sink_name) { v->cb(NULL, v->ud); return; }
    pa_operation *op = pa_context_get_sink_info_by_name(c, i->default_sink_name, sink_info_cb, v);
    if (op) pa_operation_unref(op);
}

static void refresh(Vol *v)
{
    pa_operation *op = pa_context_get_server_info(v->ctx, server_info_cb, v);
    if (op) pa_operation_unref(op);
}

static void subscribe_cb(pa_context *c, pa_subscription_event_type_t t, uint32_t idx, void *ud)
{
    (void)c; (void)t; (void)idx;
    refresh(ud);
}

static gboolean retry_cb(gpointer ud)
{
    Vol *v = ud;
    v->retry_id = 0;
    if (v->ctx) {
        pa_context_set_state_callback(v->ctx, NULL, NULL);
        pa_context_unref(v->ctx);
        v->ctx = NULL;
    }
    vol_connect(v);
    return G_SOURCE_REMOVE;
}

static void schedule_retry(Vol *v)
{
    if (!v->retry_id) v->retry_id = g_timeout_add_seconds(5, retry_cb, v);
}

static void state_cb(pa_context *c, void *ud)
{
    Vol *v = ud;
    switch (pa_context_get_state(c)) {
    case PA_CONTEXT_READY: {
        pa_context_set_subscribe_callback(c, subscribe_cb, v);
        pa_operation *op = pa_context_subscribe(c, PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SERVER, NULL, NULL);
        if (op) pa_operation_unref(op);
        refresh(v);
        break;
    }
    case PA_CONTEXT_FAILED:
    case PA_CONTEXT_TERMINATED:
        v->cb(NULL, v->ud);
        schedule_retry(v);   /* context is cleaned up in retry_cb, never inside its own callback */
        break;
    default:
        break;
    }
}

static void vol_connect(Vol *v)
{
    v->ctx = pa_context_new(pa_glib_mainloop_get_api(v->ml), "aurel-login-greeter");
    pa_context_set_state_callback(v->ctx, state_cb, v);
    if (pa_context_connect(v->ctx, NULL, v->autospawn ? PA_CONTEXT_NOFLAGS : PA_CONTEXT_NOAUTOSPAWN, NULL) < 0) {
        v->cb(NULL, v->ud);
        schedule_retry(v);
    }
}

void vol_status_start(gboolean autospawn, StatusIconCb cb, gpointer ud)
{
    Vol *v = g_new0(Vol, 1);
    v->ml = pa_glib_mainloop_new(NULL);
    v->autospawn = autospawn;
    v->cb = cb;
    v->ud = ud;
    vol_connect(v);
}
