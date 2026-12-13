#include "refresh_coalescer.h"

struct _McSessionRefreshCoalescer {
    GMainContext *context;
    GSource *source;
    guint delay_ms;
    McSessionRefreshFunc callback;
    gpointer user_data;
    GDestroyNotify destroy;
};

static gboolean refresh_timeout(gpointer data)
{
    McSessionRefreshCoalescer *coalescer = data;
    GSource *source = coalescer->source;
    coalescer->source = NULL;
    if (source) g_source_unref(source);
    coalescer->callback(coalescer->user_data);
    return G_SOURCE_REMOVE;
}

McSessionRefreshCoalescer *mc_session_refresh_coalescer_new(
    GMainContext *context, guint delay_ms, McSessionRefreshFunc callback,
    gpointer user_data, GDestroyNotify destroy)
{
    if (!callback || delay_ms == 0U || delay_ms > 1000U) return NULL;
    McSessionRefreshCoalescer *coalescer = g_try_new0(
        McSessionRefreshCoalescer, 1);
    if (!coalescer) return NULL;
    coalescer->context = g_main_context_ref(context ? context
                                                  : g_main_context_default());
    coalescer->delay_ms = delay_ms;
    coalescer->callback = callback;
    coalescer->user_data = user_data;
    coalescer->destroy = destroy;
    return coalescer;
}

void mc_session_refresh_coalescer_queue(McSessionRefreshCoalescer *coalescer)
{
    if (!coalescer || coalescer->source) return;
    GSource *source = g_timeout_source_new(coalescer->delay_ms);
    g_source_set_callback(source, refresh_timeout, coalescer, NULL);
    if (g_source_attach(source, coalescer->context) == 0U) {
        g_source_destroy(source);
        g_source_unref(source);
        return;
    }
    coalescer->source = source;
}

void mc_session_refresh_coalescer_cancel(McSessionRefreshCoalescer *coalescer)
{
    if (!coalescer || !coalescer->source) return;
    g_source_destroy(coalescer->source);
    g_source_unref(coalescer->source);
    coalescer->source = NULL;
}

void mc_session_refresh_coalescer_free(McSessionRefreshCoalescer *coalescer)
{
    if (!coalescer) return;
    mc_session_refresh_coalescer_cancel(coalescer);
    if (coalescer->destroy) coalescer->destroy(coalescer->user_data);
    g_main_context_unref(coalescer->context);
    g_free(coalescer);
}
