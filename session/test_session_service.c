#include "session_service.h"

#include "session_identity.h"
#include "topology_variant.h"

#include <unistd.h>

#define SESSION_PATH "/org/maccontrol/Maccontrold/Session"
#define SESSION_IFACE "org.maccontrol.Maccontrold.Session1"
#define ERROR_UNAVAILABLE "org.maccontrol.Error.ProviderUnavailable"

typedef struct {
    GMainLoop *loop;
    GVariant *reply;
    GError *error;
} AsyncCall;

typedef struct {
    GMainLoop *loop;
    guint remaining;
    guint succeeded;
    guint limited;
    guint unexpected_errors;
} TrafficRun;

static GVariant *call_method(GDBusConnection *connection, const gchar *name,
    const gchar *method, GVariant *parameters, const GVariantType *reply_type,
    GError **error);

static GDBusConnection *new_bus_connection(const gchar *address, GError **error)
{
    GDBusConnection *connection = g_dbus_connection_new_for_address_sync(
        address, G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                 G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
        NULL, NULL, error);
    if (connection) g_dbus_connection_set_exit_on_close(connection, FALSE);
    return connection;
}

static void call_done(GObject *source, GAsyncResult *result, gpointer data)
{
    AsyncCall *call = data;
    call->reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),
                                                 result, &call->error);
    g_main_loop_quit(call->loop);
}

static void traffic_call_done(GObject *source, GAsyncResult *result,
                              gpointer data)
{
    TrafficRun *run = data;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(
        G_DBUS_CONNECTION(source), result, &error);
    if (reply) {
        run->succeeded++;
        g_variant_unref(reply);
    } else if (g_error_matches(error, G_DBUS_ERROR,
                               G_DBUS_ERROR_LIMITS_EXCEEDED)) {
        run->limited++;
    } else {
        run->unexpected_errors++;
    }
    g_clear_error(&error);
    g_assert_cmpuint(run->remaining, >, 0U);
    if (--run->remaining == 0U) g_main_loop_quit(run->loop);
}

static void exercise_request_traffic(GDBusConnection *client,
                                     const gchar *name)
{
    TrafficRun run = {
        .loop = g_main_loop_new(NULL, FALSE),
        .remaining = 96U
    };
    for (guint i = 0; i < run.remaining; i++) {
        g_dbus_connection_call(client, name, SESSION_PATH, SESSION_IFACE,
            "GetVersion", NULL, G_VARIANT_TYPE("(ss)"),
            G_DBUS_CALL_FLAGS_NONE, 2000, NULL, traffic_call_done, &run);
    }
    g_main_loop_run(run.loop);
    g_main_loop_unref(run.loop);
    g_assert_cmpuint(run.succeeded, >, 0U);
    g_assert_cmpuint(run.unexpected_errors, ==, 0U);
    g_assert_cmpuint(run.succeeded + run.limited, ==, 96U);
    for (guint i = 0; i < 200U; i++) {
        GError *error = NULL;
        GVariant *reply = call_method(client, name, "GetVersion", NULL,
            G_VARIANT_TYPE("(ss)"), &error);
        g_assert_no_error(error);
        g_assert_nonnull(reply);
        g_variant_unref(reply);
    }
}

static GVariant *call_method(GDBusConnection *connection, const gchar *name,
    const gchar *method, GVariant *parameters, const GVariantType *reply_type,
    GError **error)
{
    AsyncCall call = {.loop = g_main_loop_new(NULL, FALSE)};
    g_dbus_connection_call(connection, name, SESSION_PATH, SESSION_IFACE,
        method, parameters, reply_type, G_DBUS_CALL_FLAGS_NONE, 2000, NULL,
        call_done, &call);
    g_main_loop_run(call.loop);
    g_main_loop_unref(call.loop);
    if (call.error) {
        g_propagate_error(error, call.error);
        return NULL;
    }
    return call.reply;
}

static GVariant *call_introspect(GDBusConnection *connection, const gchar *name,
                                 GError **error)
{
    AsyncCall call = {.loop = g_main_loop_new(NULL, FALSE)};
    g_dbus_connection_call(connection, name, SESSION_PATH,
        "org.freedesktop.DBus.Introspectable", "Introspect", NULL,
        G_VARIANT_TYPE("(s)"), G_DBUS_CALL_FLAGS_NONE, 2000, NULL,
        call_done, &call);
    g_main_loop_run(call.loop);
    g_main_loop_unref(call.loop);
    if (call.error) {
        g_propagate_error(error, call.error);
        return NULL;
    }
    return call.reply;
}

static void assert_interface_methods_match(GDBusInterfaceInfo *left,
                                           GDBusInterfaceInfo *right)
{
    guint left_count = 0, right_count = 0;
    while (left->methods[left_count]) left_count++;
    while (right->methods[right_count]) right_count++;
    g_assert_cmpuint(left_count, ==, right_count);
    for (guint i = 0; left->methods[i]; i++) {
        GDBusMethodInfo *match = g_dbus_interface_info_lookup_method(
            right, left->methods[i]->name);
        g_assert_nonnull(match);
        guint left_args = 0, right_args = 0;
        while (left->methods[i]->out_args[left_args]) left_args++;
        while (match->out_args[right_args]) right_args++;
        g_assert_cmpuint(left_args, ==, right_args);
        for (guint j = 0; left->methods[i]->out_args[j]; j++)
            g_assert_cmpstr(left->methods[i]->out_args[j]->signature, ==,
                            match->out_args[j]->signature);
    }
}

static GVariant *make_topology(void)
{
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&builder, "{sv}", "monitors",
        g_variant_new_array(G_VARIANT_TYPE("(sa{sv})"), NULL, 0));
    g_variant_builder_add(&builder, "{sv}", "outputs",
        g_variant_new_array(G_VARIANT_TYPE("(sa{sv})"), NULL, 0));
    g_variant_builder_add(&builder, "{sv}", "providers",
        g_variant_new_array(G_VARIANT_TYPE("(sa{sv})"), NULL, 0));
    g_variant_builder_add(&builder, "{sv}", "provider-state",
                          g_variant_new_string("fresh"));
    return g_variant_ref_sink(g_variant_builder_end(&builder));
}

static void test_session_api_and_freshness(void)
{
    GTestDBus *bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(bus);
    const gchar *address = g_test_dbus_get_bus_address(bus);
    GError *error = NULL;
    GDBusConnection *service_connection = new_bus_connection(address, &error);
    g_assert_no_error(error);
    GDBusConnection *client = new_bus_connection(address, &error);
    g_assert_no_error(error);
    McSessionService *service = mc_session_service_new(service_connection,
        "session-c2", getuid(), &error);
    g_assert_no_error(error);
    g_assert_nonnull(service);
    GVariant *introspection_reply = call_introspect(client,
        mc_session_service_get_bus_name(service), &error);
    g_assert_no_error(error);
    const gchar *runtime_xml = NULL;
    g_variant_get(introspection_reply, "(&s)", &runtime_xml);
    GDBusNodeInfo *runtime_node = g_dbus_node_info_new_for_xml(runtime_xml,
                                                               &error);
    g_assert_no_error(error);
    gchar *declared_xml = NULL;
    g_assert_true(g_file_get_contents(MC_SOURCE_DIR
        "/data/session/org.maccontrol.Maccontrold.Session1.xml",
        &declared_xml, NULL, &error));
    g_assert_no_error(error);
    GDBusNodeInfo *declared_node = g_dbus_node_info_new_for_xml(declared_xml,
                                                                &error);
    g_assert_no_error(error);
    assert_interface_methods_match(
        g_dbus_node_info_lookup_interface(runtime_node, SESSION_IFACE),
        g_dbus_node_info_lookup_interface(declared_node, SESSION_IFACE));
    g_dbus_node_info_unref(declared_node);
    g_free(declared_xml);
    g_dbus_node_info_unref(runtime_node);
    g_variant_unref(introspection_reply);
    GVariant *reply = call_method(client,
        mc_session_service_get_bus_name(service), "GetDisplayTopology", NULL,
        G_VARIANT_TYPE("(a{sv})"), &error);
    g_assert_null(reply);
    g_assert_nonnull(error);
    gchar *remote_error = g_dbus_error_get_remote_error(error);
    g_assert_cmpstr(remote_error, ==, ERROR_UNAVAILABLE);
    g_free(remote_error);
    g_clear_error(&error);

    GVariant *version = call_method(client,
        mc_session_service_get_bus_name(service), "GetVersion", NULL,
        G_VARIANT_TYPE("(ss)"), &error);
    g_assert_no_error(error);
    const gchar *daemon_version = NULL, *api_major = NULL;
    g_variant_get(version, "(&s&s)", &daemon_version, &api_major);
    g_assert_cmpstr(daemon_version, ==, "0.1.0");
    g_assert_cmpstr(api_major, ==, "1");
    g_variant_unref(version);

    exercise_request_traffic(client, mc_session_service_get_bus_name(service));

    GVariant *topology = make_topology();
    g_assert_true(mc_session_service_publish_topology(service, topology,
        g_get_monotonic_time(), &error));
    g_assert_no_error(error);
    GVariant *capabilities = call_method(client,
        mc_session_service_get_bus_name(service), "GetCapabilities", NULL,
        G_VARIANT_TYPE("(as)"), &error);
    g_assert_no_error(error);
    GVariant *capability_array = g_variant_get_child_value(capabilities, 0);
    g_assert_cmpuint(g_variant_n_children(capability_array), ==, 1U);
    g_variant_unref(capability_array);
    g_variant_unref(capabilities);
    reply = call_method(client,
        mc_session_service_get_bus_name(service), "GetDisplayTopology", NULL,
        G_VARIANT_TYPE("(a{sv})"), &error);
    g_assert_no_error(error);
    GVariant *status = g_variant_get_child_value(reply, 0);
    const gchar *provider_state = NULL;
    g_assert_true(g_variant_lookup(status, "provider-state", "&s",
                                   &provider_state));
    g_assert_cmpstr(provider_state, ==, "fresh");
    g_variant_unref(status);
    g_variant_unref(reply);

    g_assert_true(mc_session_service_publish_topology(service, topology,
        g_get_monotonic_time() - MC_SESSION_TOPOLOGY_MAX_AGE_US * 2, &error));
    reply = call_method(client, mc_session_service_get_bus_name(service),
        "GetDisplayTopology", NULL, G_VARIANT_TYPE("(a{sv})"), &error);
    g_assert_null(reply);
    g_assert_nonnull(error);
    remote_error = g_dbus_error_get_remote_error(error);
    g_assert_cmpstr(remote_error, ==, ERROR_UNAVAILABLE);
    g_free(remote_error);
    g_clear_error(&error);

    GVariant *bad_args = call_method(client,
        mc_session_service_get_bus_name(service), "GetVersion",
        g_variant_new("(s)", "unexpected"), G_VARIANT_TYPE("(ss)"),
        &error);
    g_assert_null(bad_args);
    g_assert_nonnull(error);
    g_clear_error(&error);

    GVariant *unsupported = call_method(client,
        mc_session_service_get_bus_name(service), "UnsupportedMethod", NULL,
        NULL, &error);
    g_assert_null(unsupported);
    g_assert_nonnull(error);
    g_clear_error(&error);

    McSessionService *duplicate = mc_session_service_new(service_connection,
        "session-c2", getuid(), &error);
    g_assert_null(duplicate);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_EXISTS);
    g_clear_error(&error);
    McSessionService *wrong_uid = mc_session_service_new(service_connection,
        "session-other", getuid() + 1U, &error);
    g_assert_null(wrong_uid);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED);
    g_clear_error(&error);
    McSessionService *invalid_session = mc_session_service_new(
        service_connection, "bad\n-id", getuid(), &error);
    g_assert_null(invalid_session);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
    g_clear_error(&error);

    GDBusConnection *second_connection = new_bus_connection(address, &error);
    g_assert_no_error(error);
    McSessionService *second_service = mc_session_service_new(second_connection,
        "session-d3", getuid(), &error);
    g_assert_no_error(error);
    g_assert_nonnull(second_service);
    g_assert_cmpstr(mc_session_service_get_bus_name(second_service), !=,
                    mc_session_service_get_bus_name(service));
    version = call_method(client, mc_session_service_get_bus_name(second_service),
        "GetVersion", NULL, G_VARIANT_TYPE("(ss)"), &error);
    g_assert_no_error(error);
    g_assert_nonnull(version);
    g_variant_unref(version);

    GDBusConnection *disconnected = new_bus_connection(address, &error);
    g_assert_no_error(error);
    g_assert_true(g_dbus_connection_close_sync(disconnected, NULL, &error));
    g_assert_no_error(error);
    McSessionService *unavailable = mc_session_service_new(disconnected,
        "session-e4", getuid(), &error);
    g_assert_null(unavailable);
    g_assert_nonnull(error);
    g_clear_error(&error);
    g_object_unref(disconnected);

    /* A closed provider connection drops its name; a supervisor can recreate
     * the session service when the user bus is available again. */
    const gchar *second_name = mc_session_service_get_bus_name(second_service);
    g_assert_true(g_dbus_connection_close_sync(second_connection, NULL,
                                                &error));
    g_assert_no_error(error);
    version = call_method(client, second_name, "GetVersion", NULL,
        G_VARIANT_TYPE("(ss)"), &error);
    g_assert_null(version);
    g_assert_nonnull(error);
    g_clear_error(&error);
    mc_session_service_free(second_service);
    g_object_unref(second_connection);

    second_connection = new_bus_connection(address, &error);
    g_assert_no_error(error);
    second_service = mc_session_service_new(second_connection,
        "session-d3", getuid(), &error);
    g_assert_no_error(error);
    g_assert_nonnull(second_service);
    version = call_method(client, mc_session_service_get_bus_name(second_service),
        "GetVersion", NULL, G_VARIANT_TYPE("(ss)"), &error);
    g_assert_no_error(error);
    g_assert_nonnull(version);
    g_variant_unref(version);

    g_variant_unref(topology);
    mc_session_service_free(second_service);
    mc_session_service_free(service);
    g_dbus_connection_close_sync(client, NULL, NULL);
    g_dbus_connection_close_sync(second_connection, NULL, NULL);
    g_dbus_connection_close_sync(service_connection, NULL, NULL);
    g_object_unref(client);
    g_object_unref(second_connection);
    g_object_unref(service_connection);
    g_test_dbus_down(bus);
    g_object_unref(bus);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/session-service/api-freshness-authorization",
                    test_session_api_and_freshness);
    return g_test_run();
}
