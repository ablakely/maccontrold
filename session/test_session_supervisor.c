#include "session_supervisor.h"

#include <unistd.h>

typedef struct {
    GMainLoop *loop;
    gboolean online;
    guint online_changes;
    guint offline_changes;
} StateTrace;

static void state_changed(gboolean online, McSessionService *service,
                          const gchar *detail, gpointer data)
{
    StateTrace *trace = data;
    if (online) g_assert_nonnull(service);
    else g_assert_null(service);
    (void)detail;
    trace->online = online;
    if (online) trace->online_changes++;
    else trace->offline_changes++;
    if (trace->loop) g_main_loop_quit(trace->loop);
}

static gboolean timeout_loop(gpointer data)
{
    g_main_loop_quit(data);
    return G_SOURCE_CONTINUE;
}

static gboolean wait_for_state(StateTrace *trace, gboolean online,
                               guint timeout_ms)
{
    gint64 deadline = g_get_monotonic_time() +
                      (gint64)timeout_ms * 1000LL;
    while (trace->online != online && g_get_monotonic_time() < deadline) {
        trace->loop = g_main_loop_new(NULL, FALSE);
        guint timeout = g_timeout_add(timeout_ms, timeout_loop, trace->loop);
        g_main_loop_run(trace->loop);
        if (timeout) g_source_remove(timeout);
        g_main_loop_unref(trace->loop);
        trace->loop = NULL;
    }
    return trace->online == online;
}

static void test_bus_restart_reconnects_service(void)
{
    GTestDBus *bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(bus);
    StateTrace trace = {0};
    GError *error = NULL;
    McSessionSupervisor *supervisor = mc_session_supervisor_new(
        "session-supervisor", getuid(), 10U, 80U, state_changed, &trace,
        NULL, &error);
    g_assert_no_error(error);
    g_assert_nonnull(supervisor);
    g_assert_true(wait_for_state(&trace, TRUE, 3000U));
    g_assert_true(mc_session_supervisor_is_online(supervisor));
    g_assert_cmpuint(trace.online_changes, ==, 1U);

    g_test_dbus_down(bus);
    g_assert_true(wait_for_state(&trace, FALSE, 3000U));
    g_assert_false(mc_session_supervisor_is_online(supervisor));
    g_test_dbus_up(bus);
    g_assert_true(wait_for_state(&trace, TRUE, 3000U));
    g_assert_true(mc_session_supervisor_is_online(supervisor));
    g_assert_cmpuint(trace.online_changes, ==, 2U);
    g_assert_cmpuint(trace.offline_changes, ==, 1U);

    mc_session_supervisor_free(supervisor);
    g_test_dbus_down(bus);
    g_object_unref(bus);
}

static void test_bus_absent_at_startup(void)
{
    gchar *original_address = g_strdup(g_getenv("DBUS_SESSION_BUS_ADDRESS"));
    g_unsetenv("DBUS_SESSION_BUS_ADDRESS");
    GTestDBus *bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    StateTrace trace = {0};
    GError *error = NULL;
    McSessionSupervisor *supervisor = mc_session_supervisor_new(
        "session-delayed-bus", getuid(), 10U, 80U, state_changed, &trace,
        NULL, &error);
    g_assert_no_error(error);
    g_assert_nonnull(supervisor);
    g_assert_false(mc_session_supervisor_is_online(supervisor));
    g_test_dbus_up(bus);
    g_assert_true(wait_for_state(&trace, TRUE, 3000U));
    g_assert_true(mc_session_supervisor_is_online(supervisor));
    mc_session_supervisor_free(supervisor);
    g_test_dbus_down(bus);
    g_object_unref(bus);
    if (original_address)
        g_setenv("DBUS_SESSION_BUS_ADDRESS", original_address, TRUE);
    else
        g_unsetenv("DBUS_SESSION_BUS_ADDRESS");
    g_free(original_address);
}

static void test_retry_bounds(void)
{
    GError *error = NULL;
    McSessionSupervisor *supervisor = mc_session_supervisor_new(
        "session-bounds", getuid(), 5U, 80U, NULL, NULL, NULL, &error);
    g_assert_null(supervisor);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
    g_clear_error(&error);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/session-supervisor/retry-bounds", test_retry_bounds);
    g_test_add_func("/session-supervisor/bus-absent-startup",
                    test_bus_absent_at_startup);
    g_test_add_func("/session-supervisor/bus-restart-reconnect",
                    test_bus_restart_reconnects_service);
    return g_test_run();
}
