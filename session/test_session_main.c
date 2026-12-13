#include <gio/gio.h>
#include <errno.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef MC_SESSION_MAIN_PATH
#error "MC_SESSION_MAIN_PATH must name the test session executable"
#endif

#define SESSION_BUS_NAME "org.maccontrol.Maccontrold.Session.S_666978747572652d73657373696f6e"
#define SESSION_OBJECT_PATH "/org/maccontrol/Maccontrold/Session"
#define SESSION_INTERFACE "org.maccontrol.Maccontrold.Session1"

static gchar **child_environment(gboolean mismatch)
{
    gchar **environment = g_get_environ();
    environment = g_environ_setenv(environment, "XDG_SESSION_ID",
                                   "fixture-session", TRUE);
    environment = g_environ_setenv(environment, "DISPLAY",
                                   "maccontrold-no-such-display:113", TRUE);
    if (mismatch)
        environment = g_environ_setenv(environment,
            "MC_SESSION_TEST_MISMATCH", "1", TRUE);
    else
        environment = g_environ_unsetenv(environment,
            "MC_SESSION_TEST_MISMATCH");
    return environment;
}

static void test_identity_mismatch_exits_before_service_start(void)
{
    gchar *arguments[] = {(gchar *)MC_SESSION_MAIN_PATH, NULL};
    gchar **environment = child_environment(TRUE);
    gint wait_status = 0;
    GError *error = NULL;
    gboolean spawned = g_spawn_sync(NULL, arguments, environment,
        G_SPAWN_DEFAULT, NULL, NULL, NULL, NULL, &wait_status, &error);
    if (!spawned)
        g_test_message("could not start session executable: %s",
                       error ? error->message : "unknown spawn error");
    g_assert_true(spawned);
    g_assert_no_error(error);
    g_strfreev(environment);
    g_assert_true(WIFEXITED(wait_status));
    g_assert_cmpint(WEXITSTATUS(wait_status), ==, 1);
}

static GVariant *call_method(GDBusConnection *connection,
    const gchar *method, const GVariantType *reply_type, GError **error)
{
    return g_dbus_connection_call_sync(connection, SESSION_BUS_NAME,
        SESSION_OBJECT_PATH, SESSION_INTERFACE, method, NULL, reply_type,
        G_DBUS_CALL_FLAGS_NONE, 1000, NULL, error);
}

static gboolean wait_for_service(GDBusConnection *connection,
                                 GError **error_out)
{
    gint64 deadline = g_get_monotonic_time() + 4000000LL;
    while (g_get_monotonic_time() < deadline) {
        GError *error = NULL;
        GVariant *reply = call_method(connection, "GetVersion",
                                      G_VARIANT_TYPE("(ss)"), &error);
        if (reply) {
            g_variant_unref(reply);
            return TRUE;
        }
        g_clear_error(&error);
        g_usleep(20000U);
    }
    g_set_error_literal(error_out, G_IO_ERROR, G_IO_ERROR_TIMED_OUT,
                        "session executable did not register on the private bus");
    return FALSE;
}

static void test_validated_startup_read_only_service_and_shutdown(void)
{
    GTestDBus *bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(bus);
    GError *error = NULL;
    GDBusConnection *client = g_dbus_connection_new_for_address_sync(
        g_test_dbus_get_bus_address(bus),
        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
        NULL, NULL, &error);
    g_assert_no_error(error);
    g_assert_nonnull(client);
    g_dbus_connection_set_exit_on_close(client, FALSE);

    gchar *arguments[] = {(gchar *)MC_SESSION_MAIN_PATH, NULL};
    gchar **environment = child_environment(FALSE);
    GPid child = 0;
    g_assert_true(g_spawn_async(NULL, arguments, environment,
        G_SPAWN_DO_NOT_REAP_CHILD, NULL, NULL, &child, &error));
    g_assert_no_error(error);
    g_strfreev(environment);
    g_assert_true(wait_for_service(client, &error));
    g_assert_no_error(error);

    GVariant *version = call_method(client, "GetVersion",
                                    G_VARIANT_TYPE("(ss)"), &error);
    g_assert_no_error(error);
    const gchar *daemon_version = NULL;
    const gchar *api_major = NULL;
    g_variant_get(version, "(&s&s)", &daemon_version, &api_major);
    g_assert_nonnull(daemon_version);
    g_assert_cmpstr(api_major, ==, "1");
    g_variant_unref(version);

    GVariant *topology = call_method(client, "GetDisplayTopology",
                                     G_VARIANT_TYPE("(a{sv})"), &error);
    g_assert_null(topology);
    g_assert_nonnull(error);
    gchar *remote_error = g_dbus_error_get_remote_error(error);
    g_assert_cmpstr(remote_error, ==, "org.maccontrol.Error.ProviderUnavailable");
    g_free(remote_error);
    g_clear_error(&error);
    g_assert_cmpint(kill(child, 0), ==, 0);

    g_assert_cmpint(kill(child, SIGTERM), ==, 0);
    gint wait_status = 0;
    pid_t waited;
    do {
        waited = waitpid((pid_t)child, &wait_status, 0);
    } while (waited < 0 && errno == EINTR);
    g_assert_cmpint(waited, ==, (pid_t)child);
    g_assert_true(WIFEXITED(wait_status));
    g_assert_cmpint(WEXITSTATUS(wait_status), ==, 0);
    g_spawn_close_pid(child);
    GVariant *after_exit = call_method(client, "GetVersion",
                                       G_VARIANT_TYPE("(ss)"), &error);
    g_assert_null(after_exit);
    g_assert_nonnull(error);
    g_clear_error(&error);

    g_dbus_connection_close_sync(client, NULL, &error);
    g_assert_no_error(error);
    g_object_unref(client);
    g_test_dbus_down(bus);
    g_object_unref(bus);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/session-main/identity-mismatch-before-startup",
                    test_identity_mismatch_exits_before_service_start);
    g_test_add_func("/session-main/validated-startup-and-shutdown",
                    test_validated_startup_read_only_service_and_shutdown);
    return g_test_run();
}
