#include "maccontrold.h"

#include <glib-unix.h>
#include <signal.h>

struct daemon_state {
    GMainLoop *loop;
    GBusType bus_type;
    GDBusConnection *connection;
    struct mc_service *service;
    guint owner_id;
    guint retry_source;
    guint retry_attempt;
    gboolean owns_name;
    gboolean stopping;
    gint exit_status;
};

static void connect_to_bus(struct daemon_state *state);

static gboolean retry_connect(gpointer user_data)
{
    struct daemon_state *state = user_data;
    state->retry_source = 0U;
    if (!state->stopping) connect_to_bus(state);
    return G_SOURCE_REMOVE;
}

static void schedule_reconnect(struct daemon_state *state)
{
    static const guint delays[] = {1U, 2U, 4U, 8U, 16U, 30U};
    if (state->stopping || state->retry_source) return;
    guint slot = MIN(state->retry_attempt, G_N_ELEMENTS(delays) - 1U);
    guint delay = delays[slot];
    if (state->retry_attempt < G_N_ELEMENTS(delays) - 1U)
        state->retry_attempt++;
    g_warning("D-Bus unavailable; retrying in %u second(s)", delay);
    state->retry_source = g_timeout_add_seconds(delay, retry_connect, state);
}

static void detach_connection(struct daemon_state *state)
{
    state->owns_name = FALSE;
    if (state->owner_id) {
        g_bus_unown_name(state->owner_id);
        state->owner_id = 0U;
    }
    if (state->service) {
        mc_service_unregister(state->service);
        state->service = NULL;
    }
    g_clear_object(&state->connection);
}

static void name_acquired(GDBusConnection *connection, const gchar *name,
                          gpointer user_data)
{
    (void)connection;
    (void)name;
    struct daemon_state *state = user_data;
    state->owns_name = TRUE;
    state->retry_attempt = 0U;
    g_message("maccontrold read-only API is available");
}

static gboolean stop_loop(gpointer user_data)
{
    struct daemon_state *state = user_data;
    state->stopping = TRUE;
    g_main_loop_quit(state->loop);
    return G_SOURCE_REMOVE;
}

static void bus_closed(GDBusConnection *connection, gboolean remote_peer_vanished,
                       GError *error, gpointer user_data)
{
    (void)remote_peer_vanished;
    struct daemon_state *state = user_data;
    if (connection != state->connection) return;
    if (error) g_warning("D-Bus connection closed: %s", error->message);
    detach_connection(state);
    schedule_reconnect(state);
}

static void name_owner_changed(GDBusConnection *connection, const gchar *name,
                               gpointer user_data)
{
    (void)name;
    struct daemon_state *state = user_data;
    if (state->stopping || g_dbus_connection_is_closed(connection)) return;
    state->exit_status = 1;
    state->stopping = TRUE;
    g_printerr("Could not own the MacControl D-Bus name; another instance may be active\n");
    g_main_loop_quit(state->loop);
}

static void bus_ready(GObject *source, GAsyncResult *result,
                      gpointer user_data)
{
    (void)source;
    struct daemon_state *state = user_data;
    GError *error = NULL;
    GDBusConnection *connection = g_bus_get_finish(result, &error);
    if (state->stopping) {
        g_clear_object(&connection);
        g_clear_error(&error);
        return;
    }
    if (!connection || g_dbus_connection_is_closed(connection)) {
        if (error) g_warning("Cannot connect to D-Bus: %s", error->message);
        g_clear_error(&error);
        g_clear_object(&connection);
        schedule_reconnect(state);
        return;
    }

    const struct mc_platform_roots roots = {
        .sysfs_root = "/sys",
        .proc_root = "/proc",
        .os_release_path = "/etc/os-release"
    };
    struct mc_service *service = mc_service_register(connection, &roots,
                                                       &error);
    if (!service) {
        g_warning("Cannot register MacControl object: %s",
                  error ? error->message : "unknown error");
        g_clear_error(&error);
        g_object_unref(connection);
        schedule_reconnect(state);
        return;
    }
    g_dbus_connection_set_exit_on_close(connection, FALSE);
    state->connection = connection;
    state->service = service;
    g_signal_connect(connection, "closed", G_CALLBACK(bus_closed), state);
    state->owner_id = g_bus_own_name_on_connection(connection,
        MACCONTROLD_BUS_NAME, G_BUS_NAME_OWNER_FLAGS_NONE,
        name_acquired, name_owner_changed, state, NULL);
}

static void connect_to_bus(struct daemon_state *state)
{
    if (state->stopping || state->connection) return;
    g_bus_get(state->bus_type, NULL, bus_ready, state);
}

static void print_usage(const gchar *program)
{
    g_print("Usage: %s [--session-bus]\n"
            "Run the read-only MacControl platform service.\n"
            "  --session-bus  Use the user session bus for isolated development\n"
            "  --version       Print the daemon and API versions\n", program);
}

int main(int argc, char **argv)
{
    gboolean session_bus = FALSE;
    for (int i = 1; i < argc; i++) {
        if (g_strcmp0(argv[i], "--session-bus") == 0) session_bus = TRUE;
        else if (g_strcmp0(argv[i], "--version") == 0) {
            g_print("maccontrold %s (API major %s)\n", MACCONTROLD_VERSION,
                    MACCONTROLD_API_MAJOR);
            return 0;
        } else if (g_strcmp0(argv[i], "--help") == 0 ||
                   g_strcmp0(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            g_printerr("Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 2;
        }
    }

    struct daemon_state state = {
        .loop = g_main_loop_new(NULL, FALSE),
        .bus_type = session_bus ? G_BUS_TYPE_SESSION : G_BUS_TYPE_SYSTEM
    };
    guint sigint_id = g_unix_signal_add(SIGINT, stop_loop, &state);
    guint sigterm_id = g_unix_signal_add(SIGTERM, stop_loop, &state);
    connect_to_bus(&state);
    g_main_loop_run(state.loop);
    g_source_remove(sigint_id);
    g_source_remove(sigterm_id);
    if (state.retry_source) g_source_remove(state.retry_source);
    detach_connection(&state);
    g_main_loop_unref(state.loop);
    return state.exit_status;
}
