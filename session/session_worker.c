#include "session_worker.h"

#include "topology_variant.h"

struct _McSessionWorker {
    gatomicrefcount references;
    McSessionWorkerQueryFunc query;
    McSessionWorkerCompleteFunc complete;
    gpointer user_data;
    GDestroyNotify destroy;
    GCancellable *cancellable;
    gboolean in_flight;
    gboolean closing;
};

typedef struct {
    McSessionWorker *worker;
    guint64 generation;
} WorkerRun;

static McSessionWorker *worker_ref(McSessionWorker *worker)
{
    g_atomic_ref_count_inc(&worker->references);
    return worker;
}

static void worker_unref(McSessionWorker *worker)
{
    if (!g_atomic_ref_count_dec(&worker->references)) return;
    if (worker->destroy) worker->destroy(worker->user_data);
    g_clear_object(&worker->cancellable);
    g_free(worker);
}

static void worker_run_free(gpointer data)
{
    WorkerRun *run = data;
    worker_unref(run->worker);
    g_free(run);
}

static void worker_thread(GTask *task, gpointer source_object,
                          gpointer task_data, GCancellable *cancellable)
{
    WorkerRun *run = task_data;
    McSessionWorker *worker = run->worker;
    (void)source_object;
    GError *error = NULL;
    GVariant *result = worker->query(cancellable, worker->user_data, &error);
    if (!result && !error)
        g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "Session query returned neither data nor error");
    if (result && (!g_variant_is_of_type(result, G_VARIANT_TYPE("a{sv}")) ||
                   g_variant_get_size(result) >
                       MC_TOPOLOGY_MAX_RESPONSE_BYTES)) {
        g_variant_unref(result);
        result = NULL;
        g_clear_error(&error);
        g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Session query result is invalid or over the limit");
    }
    if (result) {
        g_clear_error(&error);
        /* The query callback transfers its reference to us. Sink only when a
         * callback returned a floating variant; ref_sink on a non-floating
         * value would add a reference that the callback no longer owns. */
        if (g_variant_is_floating(result)) g_variant_ref_sink(result);
        g_task_return_pointer(task, result,
                              (GDestroyNotify)g_variant_unref);
    } else {
        g_task_return_error(task, error);
    }
}

static void worker_done(GObject *source, GAsyncResult *result, gpointer data)
{
    GTask *task = G_TASK(result);
    WorkerRun *run = g_task_get_task_data(task);
    McSessionWorker *worker = run->worker;
    (void)source;
    GError *error = NULL;
    GVariant *value = g_task_propagate_pointer(task, &error);
    worker->in_flight = FALSE;
    g_clear_object(&worker->cancellable);
    if (!worker->closing)
        worker->complete(run->generation, value, error, worker->user_data);
    g_clear_pointer(&value, g_variant_unref);
    g_clear_error(&error);
    (void)data;
}

McSessionWorker *mc_session_worker_new(McSessionWorkerQueryFunc query,
    McSessionWorkerCompleteFunc complete, gpointer user_data,
    GDestroyNotify destroy)
{
    if (!query || !complete) return NULL;
    McSessionWorker *worker = g_try_new0(McSessionWorker, 1);
    if (!worker) return NULL;
    g_atomic_ref_count_init(&worker->references);
    worker->query = query;
    worker->complete = complete;
    worker->user_data = user_data;
    worker->destroy = destroy;
    return worker;
}

gboolean mc_session_worker_start(McSessionWorker *worker,
                                  guint64 generation)
{
    if (!worker || worker->closing || worker->in_flight || generation == 0U)
        return FALSE;
    WorkerRun *run = g_try_new0(WorkerRun, 1);
    if (!run) return FALSE;
    worker->cancellable = g_cancellable_new();
    if (!worker->cancellable) {
        g_free(run);
        return FALSE;
    }
    worker->in_flight = TRUE;
    run->worker = worker_ref(worker);
    run->generation = generation;
    GTask *task = g_task_new(NULL, worker->cancellable, worker_done, NULL);
    g_task_set_task_data(task, run, worker_run_free);
    g_task_run_in_thread(task, worker_thread);
    g_object_unref(task);
    return TRUE;
}

void mc_session_worker_cancel(McSessionWorker *worker)
{
    if (worker && worker->cancellable)
        g_cancellable_cancel(worker->cancellable);
}

gboolean mc_session_worker_is_in_flight(const McSessionWorker *worker)
{
    return worker && worker->in_flight;
}

void mc_session_worker_free(McSessionWorker *worker)
{
    if (!worker) return;
    worker->closing = TRUE;
    mc_session_worker_cancel(worker);
    worker_unref(worker);
}
