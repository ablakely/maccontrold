#include "maccontrold.h"

#include <glib-unix.h>
#include <signal.h>

struct daemon_state {
    GMainLoop *loop;
    gboolean owns_name;
};

static void name_acquired(GDBusConnection *connection, const gchar *name,
                          gpointer user_data)
{
    (void)connection;
    (void)name;
    struct daemon_state *state = user_data;
    state->owns_name = TRUE;
    g_message("maccontrold read-only API is available");
}

static void name_lost(GDBusConnection *connection, const gchar *name,
                      gpointer user_data)
{
    (void)connection;
    struct daemon_state *state = user_data;
    g_printerr("Could not own D-Bus name %s; another instance may be active\n",
               name);
    g_main_loop_quit(state->loop);
}

static gboolean stop_loop(gpointer user_data)
{
    g_main_loop_quit(user_data);
    return G_SOURCE_CONTINUE;
}

static void bus_closed(GDBusConnection *connection, gboolean remote_peer_vanished,
                       GError *error, gpointer user_data)
{
    (void)connection;
    (void)remote_peer_vanished;
    if (error) g_warning("D-Bus connection closed: %s", error->message);
    g_main_loop_quit(((struct daemon_state *)user_data)->loop);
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

    GError *error = NULL;
    GBusType bus_type = session_bus ? G_BUS_TYPE_SESSION : G_BUS_TYPE_SYSTEM;
    GDBusConnection *connection = g_bus_get_sync(bus_type, NULL, &error);
    if (!connection) {
        g_printerr("Cannot connect to %s D-Bus: %s\n",
            session_bus ? "session" : "system",
            error ? error->message : "unknown error");
        g_clear_error(&error);
        return 1;
    }

    const struct mc_platform_roots roots = {
        .sysfs_root = "/sys",
        .proc_root = "/proc",
        .os_release_path = "/etc/os-release"
    };
    struct mc_service *service = mc_service_register(connection, &roots,
                                                       &error);
    if (!service) {
        g_printerr("Cannot register MacControl object: %s\n",
                   error ? error->message : "unknown error");
        g_clear_error(&error);
        g_object_unref(connection);
        return 1;
    }

    struct daemon_state state = {.loop = g_main_loop_new(NULL, FALSE)};
    guint owner_id = g_bus_own_name_on_connection(connection,
        MACCONTROLD_BUS_NAME, G_BUS_NAME_OWNER_FLAGS_NONE,
        name_acquired, name_lost, &state, NULL);
    g_signal_connect(connection, "closed", G_CALLBACK(bus_closed), &state);
    guint sigint_id = g_unix_signal_add(SIGINT, stop_loop, state.loop);
    guint sigterm_id = g_unix_signal_add(SIGTERM, stop_loop, state.loop);
    g_main_loop_run(state.loop);
    g_source_remove(sigint_id);
    g_source_remove(sigterm_id);
    g_bus_unown_name(owner_id);
    mc_service_unregister(service);
    g_main_loop_unref(state.loop);
    g_object_unref(connection);
    return state.owns_name ? 0 : 1;
}
