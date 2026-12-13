#include "session_display_pipeline.h"
#include "session_supervisor.h"

#include <unistd.h>

#define SESSION_OBJECT_PATH "/org/maccontrol/Maccontrold/Session"
#define SESSION_INTERFACE "org.maccontrol.Maccontrold.Session1"

typedef struct {
    GMainLoop *loop;
    McSessionDisplayPipeline *pipeline;
    guint online_count;
    guint offline_count;
    guint published_count;
    gchar *bus_name;
} Runtime;

typedef struct {
    guint queries;
} QueryState;

typedef gboolean (*ReadyFunc)(gpointer data);

typedef struct {
    GMainLoop *loop;
    ReadyFunc ready;
    gpointer data;
    gboolean timed_out;
} WaitState;

typedef struct {
    GMainLoop *loop;
    GVariant *reply;
    GError *error;
} MethodCall;

static gboolean wait_poll(gpointer data)
{
    WaitState *wait = data;
    if (wait->ready(wait->data)) {
        g_main_loop_quit(wait->loop);
        return G_SOURCE_CONTINUE;
    }
    return G_SOURCE_CONTINUE;
}

static gboolean wait_timeout(gpointer data)
{
    WaitState *wait = data;
    wait->timed_out = TRUE;
    g_main_loop_quit(wait->loop);
    return G_SOURCE_CONTINUE;
}

static gboolean wait_for(ReadyFunc ready, gpointer data, guint timeout_ms)
{
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    WaitState wait = {.loop = loop, .ready = ready, .data = data};
    guint poll_id = g_timeout_add(5U, wait_poll, &wait);
    guint timeout_id = g_timeout_add(timeout_ms, wait_timeout, &wait);
    if (ready(data)) g_main_loop_quit(loop);
    else g_main_loop_run(loop);
    if (poll_id) g_source_remove(poll_id);
    if (timeout_id) g_source_remove(timeout_id);
    g_main_loop_unref(loop);
    return !wait.timed_out && ready(data);
}

static GVariant *query_topology(GCancellable *cancellable, gpointer data,
                                GError **error)
{
    QueryState *state = data;
    (void)cancellable;
    (void)error;
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&builder, "{sv}", "fixture-generation",
                          g_variant_new_uint32(++state->queries));
    g_variant_builder_add(&builder, "{sv}", "outputs",
                          g_variant_new_strv((const gchar *[]){"eDP-1", NULL}, -1));
    return g_variant_ref_sink(g_variant_builder_end(&builder));
}

static void service_state_changed(gboolean online, McSessionService *service,
                                  const gchar *detail, gpointer data)
{
    Runtime *runtime = data;
    (void)detail;
    if (online) {
        g_assert_nonnull(service);
        runtime->online_count++;
        g_free(runtime->bus_name);
        runtime->bus_name = g_strdup(
            mc_session_service_get_bus_name(service));
        mc_session_display_pipeline_set_service(runtime->pipeline, service);
        mc_session_display_pipeline_invalidate(runtime->pipeline);
    } else {
        g_assert_null(service);
        runtime->offline_count++;
        mc_session_display_pipeline_set_service(runtime->pipeline, NULL);
    }
}

static void snapshot_published(guint64 generation, gboolean published,
                               const gchar *detail, gpointer data)
{
    Runtime *runtime = data;
    (void)generation;
    (void)detail;
    if (published) runtime->published_count++;
}

static gboolean initial_service_ready(gpointer data)
{
    Runtime *runtime = data;
    return runtime->online_count == 1U && runtime->published_count >= 1U;
}

static gboolean bus_loss_ready(gpointer data)
{
    Runtime *runtime = data;
    return runtime->offline_count >= 1U;
}

static gboolean replacement_service_ready(gpointer data)
{
    Runtime *runtime = data;
    return runtime->online_count >= 2U && runtime->published_count >= 2U;
}

static void method_call_done(GObject *source, GAsyncResult *result,
                             gpointer data)
{
    MethodCall *call = data;
    call->reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),
                                                result, &call->error);
    g_main_loop_quit(call->loop);
}

static GDBusConnection *connect_client(const gchar *address, GError **error)
{
    GDBusConnection *connection = g_dbus_connection_new_for_address_sync(
        address, G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                 G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
        NULL, NULL, error);
    if (connection) g_dbus_connection_set_exit_on_close(connection, FALSE);
    return connection;
}

static GVariant *get_topology(GDBusConnection *client, const gchar *bus_name,
                              GError **error)
{
    MethodCall call = {.loop = g_main_loop_new(NULL, FALSE)};
    g_dbus_connection_call(client, bus_name, SESSION_OBJECT_PATH,
        SESSION_INTERFACE, "GetDisplayTopology", NULL,
        G_VARIANT_TYPE("(a{sv})"), G_DBUS_CALL_FLAGS_NONE, 2000, NULL,
        method_call_done, &call);
    g_main_loop_run(call.loop);
    g_main_loop_unref(call.loop);
    if (call.error) {
        g_propagate_error(error, call.error);
        return NULL;
    }
    return call.reply;
}

static void assert_generation(GDBusConnection *client, const gchar *bus_name,
                              guint32 minimum)
{
    GError *error = NULL;
    GVariant *reply = get_topology(client, bus_name, &error);
    g_assert_no_error(error);
    g_assert_nonnull(reply);
    GVariant *topology = g_variant_get_child_value(reply, 0);
    guint32 generation = 0;
    g_assert_true(g_variant_lookup(topology, "fixture-generation", "u",
                                   &generation));
    g_assert_cmpuint(generation, ==, minimum);
    const gchar *provider_state = NULL;
    g_assert_true(g_variant_lookup(topology, "provider-state", "&s",
                                   &provider_state));
    g_assert_cmpstr(provider_state, ==, "fresh");
    g_variant_unref(topology);
    g_variant_unref(reply);
}

static void test_supervisor_pipeline_service_lifecycle(void)
{
    GTestDBus *bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(bus);
    GError *error = NULL;
    QueryState query = {0};
    Runtime runtime = {0};
    runtime.pipeline = mc_session_display_pipeline_new(NULL, NULL,
        query_topology, &query, NULL, snapshot_published, &runtime, NULL,
        &error);
    g_assert_no_error(error);
    g_assert_nonnull(runtime.pipeline);
    McSessionSupervisor *supervisor = mc_session_supervisor_new(
        "runtime-session", getuid(), 10U, 80U, service_state_changed,
        &runtime, NULL, &error);
    g_assert_no_error(error);
    g_assert_nonnull(supervisor);
    g_assert_true(wait_for(initial_service_ready, &runtime, 4000U));
    g_assert_true(mc_session_supervisor_is_online(supervisor));

    gchar *bus_name = g_strdup(runtime.bus_name);
    g_assert_nonnull(bus_name);
    GDBusConnection *client = connect_client(
        g_test_dbus_get_bus_address(bus), &error);
    g_assert_no_error(error);
    g_assert_nonnull(client);
    assert_generation(client, bus_name, 1U);

    g_test_dbus_down(bus);
    g_assert_true(wait_for(bus_loss_ready, &runtime, 4000U));
    g_assert_false(mc_session_supervisor_is_online(supervisor));
    g_clear_object(&client);

    g_test_dbus_up(bus);
    g_assert_true(wait_for(replacement_service_ready, &runtime, 5000U));
    g_assert_true(mc_session_supervisor_is_online(supervisor));
    client = connect_client(g_test_dbus_get_bus_address(bus), &error);
    g_assert_no_error(error);
    g_assert_nonnull(client);
    assert_generation(client, bus_name, 2U);

    g_dbus_connection_close_sync(client, NULL, &error);
    g_assert_no_error(error);
    g_object_unref(client);
    g_free(bus_name);
    g_free(runtime.bus_name);
    mc_session_display_pipeline_set_service(runtime.pipeline, NULL);
    mc_session_supervisor_free(supervisor);
    mc_session_display_pipeline_free(runtime.pipeline);
    g_test_dbus_down(bus);
    g_object_unref(bus);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/session-runtime/supervisor-pipeline-service-lifecycle",
                    test_supervisor_pipeline_service_lifecycle);
    return g_test_run();
}
