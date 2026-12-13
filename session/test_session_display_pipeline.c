#include "session_display_pipeline.h"

#include <unistd.h>

#define SESSION_PATH "/org/maccontrol/Maccontrold/Session"
#define SESSION_IFACE "org.maccontrol.Maccontrold.Session1"

typedef struct {
    guint delay_ms;
    gint queries;
    gint *destroyed;
} Provider;

typedef struct {
    GMainLoop *loop;
    McSessionDisplayPipeline *pipeline;
    McSessionService *replacement;
    guint callbacks;
    guint stale_results;
    gboolean published;
} PipelineTrace;

typedef struct {
    GMainLoop *loop;
    McSessionDisplayPipeline *pipeline;
    Provider *provider;
    gint *provider_destroyed;
    gint queries_at_free;
    gboolean timed_out;
} ShutdownTrace;

static GDBusConnection *connect_bus(const gchar *address, GError **error)
{
    return g_dbus_connection_new_for_address_sync(address,
        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
        NULL, NULL, error);
}

static GVariant *fake_query(GCancellable *cancellable, gpointer data,
                            GError **error)
{
    Provider *provider = data;
    (void)cancellable;
    (void)error;
    g_atomic_int_inc(&provider->queries);
    g_usleep((gulong)provider->delay_ms * 1000UL);
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&builder, "{sv}", "query-number",
        g_variant_new_int32(g_atomic_int_get(&provider->queries)));
    return g_variant_ref_sink(g_variant_builder_end(&builder));
}

static void provider_free(gpointer data)
{
    Provider *provider = data;
    g_atomic_int_inc(provider->destroyed);
    g_free(provider);
}

static void snapshot_published(guint64 generation, gboolean published,
    const gchar *detail, gpointer data)
{
    PipelineTrace *trace = data;
    (void)generation;
    (void)detail;
    trace->callbacks++;
    if (published) {
        trace->published = TRUE;
        g_main_loop_quit(trace->loop);
        return;
    }
    trace->stale_results++;
    mc_session_display_pipeline_set_service(trace->pipeline,
                                             trace->replacement);
    mc_session_display_pipeline_invalidate(trace->pipeline);
}

static gboolean replace_service(gpointer data)
{
    PipelineTrace *trace = data;
    mc_session_display_pipeline_set_service(trace->pipeline,
                                             trace->replacement);
    return G_SOURCE_CONTINUE;
}

static gboolean timeout_loop(gpointer data)
{
    g_main_loop_quit(data);
    return G_SOURCE_CONTINUE;
}

static gboolean free_pipeline_during_query(gpointer data)
{
    ShutdownTrace *trace = data;
    if (!trace->pipeline) return G_SOURCE_CONTINUE;
    if (g_atomic_int_get(&trace->provider->queries) == 0)
        return G_SOURCE_CONTINUE;
    trace->queries_at_free = g_atomic_int_get(&trace->provider->queries);
    mc_session_display_pipeline_free(trace->pipeline);
    trace->pipeline = NULL;
    return G_SOURCE_CONTINUE;
}

static gboolean wait_for_provider_cleanup(gpointer data)
{
    ShutdownTrace *trace = data;
    if (g_atomic_int_get(trace->provider_destroyed) > 0) {
        g_main_loop_quit(trace->loop);
        return G_SOURCE_CONTINUE;
    }
    return G_SOURCE_CONTINUE;
}

static gboolean shutdown_timeout(gpointer data)
{
    ShutdownTrace *trace = data;
    trace->timed_out = TRUE;
    g_main_loop_quit(trace->loop);
    return G_SOURCE_CONTINUE;
}

static void test_stale_result_not_published_after_service_change(void)
{
    GTestDBus *bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(bus);
    GError *error = NULL;
    GDBusConnection *connection = connect_bus(
        g_test_dbus_get_bus_address(bus), &error);
    g_assert_no_error(error);
    GDBusConnection *replacement_connection = connect_bus(
        g_test_dbus_get_bus_address(bus), &error);
    g_assert_no_error(error);
    McSessionService *first = mc_session_service_new(connection,
        "pipeline-session-a", getuid(), &error);
    g_assert_no_error(error);
    McSessionService *replacement = mc_session_service_new(
        replacement_connection,
        "pipeline-session-b", getuid(), &error);
    g_assert_no_error(error);
    Provider *provider = g_new0(Provider, 1);
    provider->delay_ms = 200U;
    gint provider_destroyed = 0;
    provider->destroyed = &provider_destroyed;
    PipelineTrace trace = {.replacement = replacement};
    McSessionDisplayPipeline *pipeline = mc_session_display_pipeline_new(
        NULL, first, fake_query, provider, provider_free, snapshot_published,
        &trace, NULL, &error);
    g_assert_no_error(error);
    g_assert_nonnull(pipeline);
    trace.pipeline = pipeline;
    trace.loop = g_main_loop_new(NULL, FALSE);
    mc_session_display_pipeline_invalidate(pipeline);
    guint replace_id = g_timeout_add(150U, replace_service, &trace);
    guint timeout_id = g_timeout_add(3000U, timeout_loop, trace.loop);
    g_main_loop_run(trace.loop);
    g_source_remove(timeout_id);
    if (replace_id) g_source_remove(replace_id);
    g_main_loop_unref(trace.loop);
    trace.loop = NULL;

    g_assert_true(trace.published);
    g_assert_cmpuint(trace.stale_results, ==, 1U);
    g_assert_cmpuint(trace.callbacks, ==, 2U);
    g_assert_cmpint(g_atomic_int_get(&provider->queries), ==, 2);
    mc_session_display_pipeline_free(pipeline);
    g_assert_cmpint(g_atomic_int_get(&provider_destroyed), ==, 1);
    mc_session_service_free(replacement);
    mc_session_service_free(first);
    g_dbus_connection_close_sync(replacement_connection, NULL, NULL);
    g_object_unref(replacement_connection);
    g_dbus_connection_close_sync(connection, NULL, NULL);
    g_object_unref(connection);
    g_test_dbus_down(bus);
    g_object_unref(bus);
}

static void test_shutdown_during_slow_query_drains_worker(void)
{
    Provider *provider = g_new0(Provider, 1);
    provider->delay_ms = 200U;
    gint provider_destroyed = 0;
    provider->destroyed = &provider_destroyed;
    GError *error = NULL;
    McSessionDisplayPipeline *pipeline = mc_session_display_pipeline_new(
        NULL, NULL, fake_query, provider, provider_free, NULL, NULL, NULL,
        &error);
    g_assert_no_error(error);
    g_assert_nonnull(pipeline);
    ShutdownTrace trace = {
        .pipeline = pipeline,
        .provider = provider,
        .provider_destroyed = &provider_destroyed
    };
    trace.loop = g_main_loop_new(NULL, FALSE);
    mc_session_display_pipeline_invalidate(pipeline);
    guint free_id = g_timeout_add(125U, free_pipeline_during_query, &trace);
    guint cleanup_id = g_timeout_add(1U, wait_for_provider_cleanup, &trace);
    guint timeout_id = g_timeout_add(3000U, shutdown_timeout, &trace);
    g_main_loop_run(trace.loop);
    if (free_id) g_source_remove(free_id);
    if (cleanup_id) g_source_remove(cleanup_id);
    if (timeout_id) g_source_remove(timeout_id);
    g_assert_null(trace.pipeline);
    g_assert_false(trace.timed_out);
    g_assert_cmpint(trace.queries_at_free, ==, 1);
    g_assert_cmpint(g_atomic_int_get(&provider_destroyed), ==, 1);
    g_main_loop_unref(trace.loop);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/session-pipeline/stale-result-after-reconnect",
        test_stale_result_not_published_after_service_change);
    g_test_add_func("/session-pipeline/shutdown-drains-worker",
        test_shutdown_during_slow_query_drains_worker);
    return g_test_run();
}
