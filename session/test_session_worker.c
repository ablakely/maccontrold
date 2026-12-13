#include "session_worker.h"

#include <string.h>

typedef struct {
    guint delay_ms;
    GMainLoop *loop;
    guint completed;
    guint destroyed;
    gboolean result_valid;
    gboolean expect_cancelled;
    gboolean return_invalid;
    gboolean return_oversized;
} WorkerProbe;

static GVariant *query_snapshot(GCancellable *cancellable, gpointer data,
                                GError **error)
{
    WorkerProbe *probe = data;
    (void)cancellable;
    (void)error;
    g_usleep((gulong)probe->delay_ms * 1000UL);
    if (probe->return_invalid)
        return g_variant_ref_sink(g_variant_new_string("not-a-dictionary"));
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE("a{sv}"));
    if (probe->return_oversized) {
        gchar *large = g_malloc0(1024U * 1024U + 2U);
        memset(large, 'x', 1024U * 1024U + 1U);
        g_variant_builder_add(&builder, "{sv}", "large-value",
                              g_variant_new_take_string(large));
    } else {
        g_variant_builder_add(&builder, "{sv}", "provider-state",
                              g_variant_new_string("fresh"));
    }
    return g_variant_ref_sink(g_variant_builder_end(&builder));
}

static void query_complete(guint64 generation, GVariant *result,
                           const GError *error, gpointer data)
{
    WorkerProbe *probe = data;
    g_assert_cmpuint(generation, ==, 42U);
    if (probe->expect_cancelled)
        g_assert_error((GError *)error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
    else if (probe->return_invalid || probe->return_oversized)
        g_assert_error((GError *)error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    else
        g_assert_no_error((GError *)error);
    probe->completed++;
    probe->result_valid = result && g_variant_is_of_type(result,
                                            G_VARIANT_TYPE("a{sv}"));
    if (probe->loop) g_main_loop_quit(probe->loop);
}

static void probe_destroy(gpointer data)
{
    WorkerProbe *probe = data;
    probe->destroyed++;
}

static gboolean stop_loop(gpointer data)
{
    g_main_loop_quit(data);
    return G_SOURCE_CONTINUE;
}

static gboolean wait_for_destroy(gpointer data)
{
    WorkerProbe *probe = data;
    if (probe->destroyed > 0U) {
        if (probe->loop) g_main_loop_quit(probe->loop);
        return G_SOURCE_CONTINUE;
    }
    return G_SOURCE_CONTINUE;
}

static void drain_worker_cleanup(WorkerProbe *probe)
{
    probe->loop = g_main_loop_new(NULL, FALSE);
    guint poll = g_timeout_add(1U, wait_for_destroy, probe);
    guint timeout = g_timeout_add(100U, stop_loop, probe->loop);
    g_main_loop_run(probe->loop);
    g_source_remove(poll);
    g_source_remove(timeout);
    g_main_loop_unref(probe->loop);
    probe->loop = NULL;
}

static void test_single_flight_and_result(void)
{
    WorkerProbe probe = {.delay_ms = 5U};
    McSessionWorker *worker = mc_session_worker_new(query_snapshot,
        query_complete, &probe, probe_destroy);
    g_assert_nonnull(worker);
    g_assert_true(mc_session_worker_start(worker, 42U));
    g_assert_true(mc_session_worker_is_in_flight(worker));
    g_assert_false(mc_session_worker_start(worker, 43U));
    probe.loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(probe.loop);
    g_main_loop_unref(probe.loop);
    probe.loop = NULL;
    g_assert_false(mc_session_worker_is_in_flight(worker));
    g_assert_cmpuint(probe.completed, ==, 1U);
    g_assert_true(probe.result_valid);
    mc_session_worker_free(worker);
    drain_worker_cleanup(&probe);
    g_assert_cmpuint(probe.destroyed, ==, 1U);
}

static void test_free_drains_before_user_data_destroy(void)
{
    WorkerProbe probe = {.delay_ms = 60U};
    McSessionWorker *worker = mc_session_worker_new(query_snapshot,
        query_complete, &probe, probe_destroy);
    g_assert_nonnull(worker);
    g_assert_true(mc_session_worker_start(worker, 42U));
    mc_session_worker_free(worker);
    g_assert_cmpuint(probe.destroyed, ==, 0U);
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    guint timeout = g_timeout_add(200U, stop_loop, loop);
    g_main_loop_run(loop);
    g_source_remove(timeout);
    g_main_loop_unref(loop);
    g_assert_cmpuint(probe.completed, ==, 0U);
    g_assert_cmpuint(probe.destroyed, ==, 1U);
}

static void test_cancel_reports_cancellation(void)
{
    WorkerProbe probe = {.delay_ms = 5U, .expect_cancelled = TRUE};
    McSessionWorker *worker = mc_session_worker_new(query_snapshot,
        query_complete, &probe, probe_destroy);
    g_assert_nonnull(worker);
    g_assert_true(mc_session_worker_start(worker, 42U));
    mc_session_worker_cancel(worker);
    probe.loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(probe.loop);
    g_main_loop_unref(probe.loop);
    probe.loop = NULL;
    g_assert_cmpuint(probe.completed, ==, 1U);
    g_assert_false(probe.result_valid);
    mc_session_worker_free(worker);
    drain_worker_cleanup(&probe);
    g_assert_cmpuint(probe.destroyed, ==, 1U);
}

static void test_invalid_result_rejected(void)
{
    WorkerProbe probe = {.delay_ms = 5U, .return_invalid = TRUE};
    McSessionWorker *worker = mc_session_worker_new(query_snapshot,
        query_complete, &probe, probe_destroy);
    g_assert_nonnull(worker);
    g_assert_true(mc_session_worker_start(worker, 42U));
    probe.loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(probe.loop);
    g_main_loop_unref(probe.loop);
    probe.loop = NULL;
    g_assert_cmpuint(probe.completed, ==, 1U);
    g_assert_false(probe.result_valid);
    mc_session_worker_free(worker);
    drain_worker_cleanup(&probe);
    g_assert_cmpuint(probe.destroyed, ==, 1U);
}

static void test_oversized_result_rejected(void)
{
    WorkerProbe probe = {.delay_ms = 5U, .return_oversized = TRUE};
    McSessionWorker *worker = mc_session_worker_new(query_snapshot,
        query_complete, &probe, probe_destroy);
    g_assert_nonnull(worker);
    g_assert_true(mc_session_worker_start(worker, 42U));
    probe.loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(probe.loop);
    g_main_loop_unref(probe.loop);
    probe.loop = NULL;
    g_assert_cmpuint(probe.completed, ==, 1U);
    g_assert_false(probe.result_valid);
    mc_session_worker_free(worker);
    g_assert_cmpuint(probe.destroyed, ==, 1U);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/session-worker/single-flight-result",
                    test_single_flight_and_result);
    g_test_add_func("/session-worker/free-drains-user-data",
                    test_free_drains_before_user_data_destroy);
    g_test_add_func("/session-worker/cancel-reports-error",
                    test_cancel_reports_cancellation);
    g_test_add_func("/session-worker/invalid-result-rejected",
                    test_invalid_result_rejected);
    g_test_add_func("/session-worker/oversized-result-rejected",
                    test_oversized_result_rejected);
    return g_test_run();
}
