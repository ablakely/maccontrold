#include "query_controller.h"

#include "refresh_coalescer.h"

struct _McSessionQueryController {
    GMainContext *context;
    McSessionRefreshCoalescer *coalescer;
    GSource *deadline_source;
    guint timeout_ms;
    guint64 generation;
    gboolean in_flight;
    gboolean timed_out;
    gboolean dirty;
    McSessionQueryStartFunc start;
    McSessionQueryTimeoutFunc timeout;
    gpointer user_data;
    GDestroyNotify destroy;
};

static gboolean query_deadline(gpointer data)
{
    McSessionQueryController *controller = data;
    GSource *source = controller->deadline_source;
    controller->deadline_source = NULL;
    if (source) g_source_unref(source);
    if (!controller->in_flight) return G_SOURCE_REMOVE;
    guint64 generation = controller->generation;
    controller->timed_out = TRUE;
    controller->timeout(generation, controller->user_data);
    return G_SOURCE_REMOVE;
}

static void start_query(gpointer data)
{
    McSessionQueryController *controller = data;
    if (controller->in_flight || !controller->dirty) return;
    controller->dirty = FALSE;
    controller->in_flight = TRUE;
    controller->timed_out = FALSE;
    controller->generation++;
    if (controller->generation == 0U) controller->generation++;
    controller->deadline_source = g_timeout_source_new(controller->timeout_ms);
    g_source_set_callback(controller->deadline_source, query_deadline,
                          controller, NULL);
    if (g_source_attach(controller->deadline_source, controller->context) == 0U) {
        g_source_destroy(controller->deadline_source);
        g_source_unref(controller->deadline_source);
        controller->deadline_source = NULL;
        controller->in_flight = FALSE;
        controller->dirty = TRUE;
        return;
    }
    controller->start(controller->generation, controller->user_data);
}

McSessionQueryController *mc_session_query_controller_new(
    GMainContext *context, guint coalesce_ms, guint timeout_ms,
    McSessionQueryStartFunc start, McSessionQueryTimeoutFunc timeout,
    gpointer user_data, GDestroyNotify destroy)
{
    if (!start || !timeout || timeout_ms == 0U || timeout_ms > 2000U)
        return NULL;
    McSessionQueryController *controller = g_try_new0(
        McSessionQueryController, 1);
    if (!controller) return NULL;
    controller->context = g_main_context_ref(context ? context
                                                    : g_main_context_default());
    controller->timeout_ms = timeout_ms;
    controller->start = start;
    controller->timeout = timeout;
    controller->user_data = user_data;
    controller->destroy = destroy;
    controller->coalescer = mc_session_refresh_coalescer_new(
        controller->context, coalesce_ms, start_query, controller, NULL);
    if (!controller->coalescer) {
        g_main_context_unref(controller->context);
        g_free(controller);
        return NULL;
    }
    return controller;
}

void mc_session_query_controller_invalidate(
    McSessionQueryController *controller)
{
    if (!controller) return;
    controller->dirty = TRUE;
    if (!controller->in_flight)
        mc_session_refresh_coalescer_queue(controller->coalescer);
}

gboolean mc_session_query_controller_complete(
    McSessionQueryController *controller, guint64 generation)
{
    if (!controller || !controller->in_flight ||
        generation != controller->generation)
        return FALSE;
    gboolean result_is_current = !controller->timed_out;
    controller->in_flight = FALSE;
    controller->timed_out = FALSE;
    if (controller->deadline_source) {
        g_source_destroy(controller->deadline_source);
        g_source_unref(controller->deadline_source);
        controller->deadline_source = NULL;
    }
    if (controller->dirty)
        mc_session_refresh_coalescer_queue(controller->coalescer);
    return result_is_current;
}

gboolean mc_session_query_controller_is_in_flight(
    const McSessionQueryController *controller)
{
    return controller && controller->in_flight;
}

void mc_session_query_controller_free(McSessionQueryController *controller)
{
    if (!controller) return;
    if (controller->deadline_source) {
        g_source_destroy(controller->deadline_source);
        g_source_unref(controller->deadline_source);
    }
    mc_session_refresh_coalescer_free(controller->coalescer);
    if (controller->destroy) controller->destroy(controller->user_data);
    g_main_context_unref(controller->context);
    g_free(controller);
}
