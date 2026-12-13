#include "session_display_pipeline.h"
#include "session_probe.h"

#include <unistd.h>

typedef struct {
    GMainLoop *loop;
    gboolean published;
    gchar *detail;
} Result;

static GDBusConnection *connect_bus(const gchar *address, GError **error)
{
    return g_dbus_connection_new_for_address_sync(address,
        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
        NULL, NULL, error);
}

static void published(guint64 generation, gboolean success,
                      const gchar *detail, gpointer data)
{
    Result *result = data;
    (void)generation;
    result->published = success;
    g_free(result->detail);
    result->detail = g_strdup(detail);
    g_main_loop_quit(result->loop);
}

static gboolean stop_loop(gpointer data)
{
    g_main_loop_quit(data);
    return G_SOURCE_CONTINUE;
}

static void test_isolated_probe_publishes_cached_snapshot(void)
{
    GTestDBus *bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(bus);
    GError *error = NULL;
    GDBusConnection *connection = connect_bus(
        g_test_dbus_get_bus_address(bus), &error);
    g_assert_no_error(error);
    McSessionService *service = mc_session_service_new(connection,
        "probe-pipeline-session", getuid(), &error);
    g_assert_no_error(error);
    const gchar *arguments[] = {"valid", NULL};
    McSessionProbe *probe = mc_session_probe_new(MC_PROBE_FIXTURE_PATH,
                                                 arguments, &error);
    g_assert_no_error(error);
    Result result = {0};
    McSessionDisplayPipeline *pipeline = mc_session_display_pipeline_new(
        NULL, service, mc_session_probe_query, probe, mc_session_probe_free,
        published, &result, NULL, &error);
    g_assert_no_error(error);
    g_assert_nonnull(pipeline);
    result.loop = g_main_loop_new(NULL, FALSE);
    mc_session_display_pipeline_invalidate(pipeline);
    guint timeout = g_timeout_add(3000U, stop_loop, result.loop);
    g_main_loop_run(result.loop);
    g_source_remove(timeout);
    g_main_loop_unref(result.loop);
    g_assert_true(result.published);
    g_assert_cmpstr(result.detail, ==, "Display snapshot published");
    mc_session_display_pipeline_free(pipeline);
    g_free(result.detail);
    mc_session_service_free(service);
    g_dbus_connection_close_sync(connection, NULL, NULL);
    g_object_unref(connection);
    g_test_dbus_down(bus);
    g_object_unref(bus);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/session-probe-pipeline/publishes-probe-result",
        test_isolated_probe_publishes_cached_snapshot);
    return g_test_run();
}
