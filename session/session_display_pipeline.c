#include "session_display_pipeline.h"

struct _McSessionDisplayPipeline {
    gatomicrefcount references;
    McSessionWorkerQueryFunc query;
    gpointer provider_data;
    GDestroyNotify provider_destroy;
    McSessionDisplayPublishedFunc published;
    gpointer user_data;
    GDestroyNotify destroy;
    McSessionService *service;
    McSessionWorker *worker;
    McSessionQueryController *controller;
    guint64 service_generation;
    guint64 query_service_generation;
    gboolean closing;
};

static McSessionDisplayPipeline *pipeline_ref(
    McSessionDisplayPipeline *pipeline)
{
    g_atomic_ref_count_inc(&pipeline->references);
    return pipeline;
}

static void pipeline_unref(McSessionDisplayPipeline *pipeline)
{
    if (!g_atomic_ref_count_dec(&pipeline->references)) return;
    if (pipeline->provider_destroy)
        pipeline->provider_destroy(pipeline->provider_data);
    if (pipeline->destroy) pipeline->destroy(pipeline->user_data);
    g_free(pipeline);
}

static GVariant *run_query(GCancellable *cancellable, gpointer data,
                           GError **error)
{
    McSessionDisplayPipeline *pipeline = data;
    return pipeline->query(cancellable, pipeline->provider_data, error);
}

static void query_started(guint64 generation, gpointer data)
{
    McSessionDisplayPipeline *pipeline = data;
    pipeline->query_service_generation = pipeline->service_generation;
    if (mc_session_worker_start(pipeline->worker, generation)) return;
    mc_session_query_controller_complete(pipeline->controller, generation);
    if (pipeline->published)
        pipeline->published(generation, FALSE,
                            "Display query worker is unavailable",
                            pipeline->user_data);
}

static void query_timed_out(guint64 generation, gpointer data)
{
    McSessionDisplayPipeline *pipeline = data;
    (void)generation;
    mc_session_worker_cancel(pipeline->worker);
}

static void query_completed(guint64 generation, GVariant *result,
                            const GError *error, gpointer data)
{
    McSessionDisplayPipeline *pipeline = data;
    if (pipeline->closing || !pipeline->controller) return;
    gboolean current = mc_session_query_controller_complete(
        pipeline->controller, generation);
    if (!current) {
        if (pipeline->published)
            pipeline->published(generation, FALSE,
                "Discarded timed-out display snapshot", pipeline->user_data);
        return;
    }
    if (pipeline->query_service_generation != pipeline->service_generation) {
        if (pipeline->published)
            pipeline->published(generation, FALSE,
                "Discarded snapshot from a previous service connection",
                pipeline->user_data);
        return;
    }
    GError *publish_error = NULL;
    gboolean published = !error && result && pipeline->service &&
        mc_session_service_publish_topology(pipeline->service, result,
            g_get_monotonic_time(), &publish_error);
    const gchar *detail = published ? "Display snapshot published" :
        error ? error->message : publish_error ? publish_error->message :
        pipeline->service ? "Display query returned no snapshot" :
                            "Session service is unavailable";
    if (pipeline->published)
        pipeline->published(generation, published, detail,
                            pipeline->user_data);
    g_clear_error(&publish_error);
}

static void worker_user_data_destroy(gpointer data)
{
    pipeline_unref(data);
}

McSessionDisplayPipeline *mc_session_display_pipeline_new(
    GMainContext *context, McSessionService *service,
    McSessionWorkerQueryFunc query, gpointer provider_data,
    GDestroyNotify provider_destroy,
    McSessionDisplayPublishedFunc published, gpointer user_data,
    GDestroyNotify destroy, GError **error)
{
    if (!query) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Display query callback is required");
        return NULL;
    }
    McSessionDisplayPipeline *pipeline = g_try_new0(
        McSessionDisplayPipeline, 1);
    if (!pipeline) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate display pipeline");
        return NULL;
    }
    g_atomic_ref_count_init(&pipeline->references);
    pipeline->query = query;
    pipeline->provider_data = provider_data;
    pipeline->provider_destroy = provider_destroy;
    pipeline->published = published;
    pipeline->user_data = user_data;
    pipeline->destroy = destroy;
    pipeline->service = service;
    McSessionDisplayPipeline *worker_data = pipeline_ref(pipeline);
    pipeline->worker = mc_session_worker_new(run_query, query_completed,
        worker_data, worker_user_data_destroy);
    if (!pipeline->worker) {
        pipeline_unref(worker_data);
        pipeline->provider_destroy = NULL;
        pipeline->destroy = NULL;
        pipeline_unref(pipeline);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to create display query worker");
        return NULL;
    }
    pipeline->service_generation = service ? 1U : 0U;
    pipeline->controller = mc_session_query_controller_new(context, 100U,
        2000U, query_started, query_timed_out, pipeline, NULL);
    if (!pipeline->controller) {
        pipeline->closing = TRUE;
        McSessionWorker *worker = pipeline->worker;
        pipeline->worker = NULL;
        pipeline->provider_destroy = NULL;
        pipeline->destroy = NULL;
        mc_session_worker_free(worker);
        pipeline_unref(pipeline);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to create display query controller");
        return NULL;
    }
    return pipeline;
}

void mc_session_display_pipeline_set_service(
    McSessionDisplayPipeline *pipeline, McSessionService *service)
{
    if (!pipeline || pipeline->closing) return;
    if (pipeline->service != service) {
        pipeline->service_generation++;
        if (pipeline->service_generation == 0U)
            pipeline->service_generation++;
    }
    pipeline->service = service;
    if (service) mc_session_query_controller_invalidate(pipeline->controller);
}

void mc_session_display_pipeline_invalidate(
    McSessionDisplayPipeline *pipeline)
{
    if (!pipeline || pipeline->closing) return;
    mc_session_query_controller_invalidate(pipeline->controller);
}

void mc_session_display_pipeline_free(McSessionDisplayPipeline *pipeline)
{
    if (!pipeline) return;
    pipeline->closing = TRUE;
    pipeline->service = NULL;
    mc_session_query_controller_free(pipeline->controller);
    pipeline->controller = NULL;
    McSessionWorker *worker = pipeline->worker;
    pipeline->worker = NULL;
    mc_session_worker_free(worker);
    pipeline_unref(pipeline);
}
