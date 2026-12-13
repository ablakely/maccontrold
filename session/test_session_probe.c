#include "session_probe.h"
#include "session_worker.h"

typedef struct {
    GMainLoop *loop;
    gboolean cancelled;
} ProbeWorkerTrace;

typedef struct {
    McSessionProbe *probe;
    ProbeWorkerTrace *trace;
} ProbeJob;

static McSessionProbe *make_probe(const gchar *mode, GError **error)
{
    const gchar *arguments[] = {mode, NULL};
    return mc_session_probe_new(MC_PROBE_FIXTURE_PATH, arguments, error);
}

static void assert_probe_rejected(const gchar *mode)
{
    GError *error = NULL;
    McSessionProbe *probe = make_probe(mode, &error);
    g_assert_no_error(error);
    g_assert_nonnull(probe);
    GVariant *result = mc_session_probe_query(NULL, probe, &error);
    g_assert_null(result);
    g_assert_nonnull(error);
    g_clear_error(&error);
    mc_session_probe_free(probe);
}

static void test_valid_framed_response(void)
{
    GError *error = NULL;
    McSessionProbe *probe = make_probe("valid", &error);
    g_assert_no_error(error);
    g_assert_nonnull(probe);
    GVariant *result = mc_session_probe_query(NULL, probe, &error);
    g_assert_no_error(error);
    const gchar *value = NULL;
    g_assert_true(g_variant_lookup(result, "probe", "&s", &value));
    g_assert_cmpstr(value, ==, "ok");
    g_variant_unref(result);
    mc_session_probe_free(probe);
}

static void test_bad_probe_responses(void)
{
    assert_probe_rejected("failure");
    assert_probe_rejected("oversized");
    assert_probe_rejected("truncated");
    assert_probe_rejected("malformed");
    assert_probe_rejected("trailing");
}

static void probe_complete(guint64 generation, GVariant *result,
                           const GError *error, gpointer data)
{
    ProbeJob *job = data;
    g_assert_cmpuint(generation, ==, 9U);
    g_assert_null(result);
    g_assert_error((GError *)error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
    job->trace->cancelled = TRUE;
    g_main_loop_quit(job->trace->loop);
}

static GVariant *run_probe(GCancellable *cancellable, gpointer data,
                           GError **error)
{
    ProbeJob *job = data;
    return mc_session_probe_query(cancellable, job->probe, error);
}

static void probe_job_free(gpointer data)
{
    ProbeJob *job = data;
    mc_session_probe_free(job->probe);
    g_free(job);
}

static gboolean cancel_worker(gpointer data)
{
    mc_session_worker_cancel(data);
    return G_SOURCE_CONTINUE;
}

static gboolean deadline_loop(gpointer data)
{
    g_main_loop_quit(data);
    return G_SOURCE_CONTINUE;
}

static void test_cancel_kills_stalled_helper(void)
{
    GError *error = NULL;
    McSessionProbe *probe = make_probe("hang", &error);
    g_assert_no_error(error);
    ProbeWorkerTrace trace = {0};
    ProbeJob *job = g_new0(ProbeJob, 1);
    job->probe = probe;
    job->trace = &trace;
    McSessionWorker *worker = mc_session_worker_new(run_probe,
        probe_complete, job, probe_job_free);
    g_assert_nonnull(worker);
    g_assert_true(mc_session_worker_start(worker, 9U));
    trace.loop = g_main_loop_new(NULL, FALSE);
    guint cancel_id = g_timeout_add(100U, cancel_worker, worker);
    guint deadline_id = g_timeout_add(3000U, deadline_loop, trace.loop);
    g_main_loop_run(trace.loop);
    g_source_remove(cancel_id);
    g_source_remove(deadline_id);
    g_main_loop_unref(trace.loop);
    g_assert_true(trace.cancelled);
    mc_session_worker_free(worker);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/session-probe/valid-framing",
                    test_valid_framed_response);
    g_test_add_func("/session-probe/reject-invalid-responses",
                    test_bad_probe_responses);
    g_test_add_func("/session-probe/cancel-stalled-helper",
                    test_cancel_kills_stalled_helper);
    return g_test_run();
}
