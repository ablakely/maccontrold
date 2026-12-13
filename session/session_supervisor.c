#include "session_supervisor.h"

#include "session_identity.h"

#include <string.h>
#include <unistd.h>

struct _McSessionSupervisor {
    gatomicrefcount references;
    GMainContext *context;
    gchar *session_id;
    uid_t session_uid;
    guint retry_min_ms;
    guint retry_max_ms;
    guint retry_delay_ms;
    guint retry_source_id;
    GSource *retry_source;
    GSource *connect_deadline;
    GCancellable *connect_cancellable;
    GDBusConnection *connection;
    gulong closed_handler;
    McSessionService *service;
    McSessionSupervisorStateFunc state_changed;
    gpointer user_data;
    GDestroyNotify destroy;
    gboolean connecting;
    gboolean online;
    gboolean state_known;
    gboolean closing;
};

static McSessionSupervisor *supervisor_ref(McSessionSupervisor *supervisor)
{
    g_atomic_ref_count_inc(&supervisor->references);
    return supervisor;
}

static void supervisor_unref(McSessionSupervisor *supervisor)
{
    if (!g_atomic_ref_count_dec(&supervisor->references)) return;
    if (supervisor->destroy) supervisor->destroy(supervisor->user_data);
    g_clear_object(&supervisor->connect_cancellable);
    g_clear_object(&supervisor->connection);
    g_clear_pointer(&supervisor->context, g_main_context_unref);
    g_free(supervisor->session_id);
    g_free(supervisor);
}

static void notify_state(McSessionSupervisor *supervisor, gboolean online,
                         const gchar *detail)
{
    if (supervisor->state_known && supervisor->online == online) return;
    supervisor->state_known = TRUE;
    supervisor->online = online;
    if (supervisor->state_changed)
        supervisor->state_changed(online, detail, supervisor->user_data);
}

static void schedule_retry(McSessionSupervisor *supervisor,
                           const gchar *detail);

static void drop_service(McSessionSupervisor *supervisor)
{
    if (supervisor->closed_handler && supervisor->connection) {
        g_signal_handler_disconnect(supervisor->connection,
                                    supervisor->closed_handler);
        supervisor->closed_handler = 0;
    }
    if (supervisor->service) {
        mc_session_service_free(supervisor->service);
        supervisor->service = NULL;
    }
    g_clear_object(&supervisor->connection);
}

static gboolean retry_timer(gpointer data);

static void schedule_retry(McSessionSupervisor *supervisor,
                           const gchar *detail)
{
    if (supervisor->closing) return;
    notify_state(supervisor, FALSE, detail);
    if (supervisor->retry_source || supervisor->connecting) return;
    guint delay = supervisor->retry_delay_ms;
    GSource *source = g_timeout_source_new(delay);
    g_source_set_callback(source, retry_timer, supervisor_ref(supervisor),
                          (GDestroyNotify)supervisor_unref);
    supervisor->retry_source_id = g_source_attach(source,
                                                   supervisor->context);
    if (supervisor->retry_source_id == 0U) {
        g_source_destroy(source);
        g_source_unref(source);
        supervisor->retry_source_id = 0U;
        return;
    }
    supervisor->retry_source = source;
    guint doubled = delay > supervisor->retry_max_ms / 2U
        ? supervisor->retry_max_ms : delay * 2U;
    supervisor->retry_delay_ms = MIN(doubled, supervisor->retry_max_ms);
}

static gboolean connect_timeout(gpointer data)
{
    McSessionSupervisor *supervisor = data;
    GSource *source = supervisor->connect_deadline;
    supervisor->connect_deadline = NULL;
    if (source) g_source_unref(source);
    if (supervisor->connect_cancellable)
        g_cancellable_cancel(supervisor->connect_cancellable);
    return G_SOURCE_REMOVE;
}

static void connection_closed(GDBusConnection *connection,
    gboolean remote_peer_vanished, GError *error, gpointer data)
{
    McSessionSupervisor *supervisor = data;
    (void)remote_peer_vanished;
    if (supervisor->connection != connection) return;
    supervisor->closed_handler = 0U;
    drop_service(supervisor);
    schedule_retry(supervisor, error ? error->message : "User bus disconnected");
}

static void supervisor_closure_unref(gpointer data, GClosure *closure)
{
    (void)closure;
    supervisor_unref(data);
}

static void connected(GObject *source, GAsyncResult *result, gpointer data)
{
    McSessionSupervisor *supervisor = data;
    GError *error = NULL;
    GDBusConnection *connection = g_dbus_connection_new_for_address_finish(
        result, &error);
    (void)source;
    supervisor->connecting = FALSE;
    if (supervisor->connect_deadline) {
        g_source_destroy(supervisor->connect_deadline);
        g_source_unref(supervisor->connect_deadline);
        supervisor->connect_deadline = NULL;
    }
    g_clear_object(&supervisor->connect_cancellable);
    if (supervisor->closing) {
        if (connection) {
            g_dbus_connection_close(connection, NULL, NULL, NULL);
            g_object_unref(connection);
        }
        g_clear_error(&error);
        supervisor_unref(supervisor);
        return;
    }
    if (!connection) {
        schedule_retry(supervisor,
            error ? error->message : "Unable to connect to user bus");
        g_clear_error(&error);
        supervisor_unref(supervisor);
        return;
    }
    g_dbus_connection_set_exit_on_close(connection, FALSE);
    McSessionService *service = mc_session_service_new(connection,
        supervisor->session_id, supervisor->session_uid, &error);
    if (!service) {
        g_dbus_connection_close(connection, NULL, NULL, NULL);
        g_object_unref(connection);
        schedule_retry(supervisor,
            error ? error->message : "Unable to register session service");
        g_clear_error(&error);
        supervisor_unref(supervisor);
        return;
    }
    supervisor->connection = connection;
    supervisor->service = service;
    supervisor->closed_handler = g_signal_connect_data(connection, "closed",
        G_CALLBACK(connection_closed), supervisor_ref(supervisor),
        supervisor_closure_unref, 0);
    supervisor->retry_delay_ms = supervisor->retry_min_ms;
    notify_state(supervisor, TRUE, "User-bus session service registered");
    supervisor_unref(supervisor);
}

static void begin_connect(McSessionSupervisor *supervisor)
{
    if (supervisor->closing || supervisor->connecting) return;
    const gchar *address = g_getenv("DBUS_SESSION_BUS_ADDRESS");
    if (!address || !address[0] || strlen(address) > 4096U) {
        schedule_retry(supervisor, "User-bus address is unavailable");
        return;
    }
    supervisor->connecting = TRUE;
    supervisor->connect_cancellable = g_cancellable_new();
    supervisor->connect_deadline = g_timeout_source_new(2000U);
    g_source_set_callback(supervisor->connect_deadline, connect_timeout,
                          supervisor, NULL);
    if (g_source_attach(supervisor->connect_deadline,
                        supervisor->context) == 0U) {
        g_source_destroy(supervisor->connect_deadline);
        g_source_unref(supervisor->connect_deadline);
        supervisor->connect_deadline = NULL;
        supervisor->connecting = FALSE;
        schedule_retry(supervisor, "Unable to start user-bus connection");
        return;
    }
    g_dbus_connection_new_for_address(address,
        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
        NULL, supervisor->connect_cancellable, connected,
        supervisor_ref(supervisor));
}

static gboolean retry_timer(gpointer data)
{
    McSessionSupervisor *supervisor = data;
    GSource *source = supervisor->retry_source;
    supervisor->retry_source = NULL;
    supervisor->retry_source_id = 0U;
    if (source) g_source_unref(source);
    begin_connect(supervisor);
    return G_SOURCE_REMOVE;
}

McSessionSupervisor *mc_session_supervisor_new(const gchar *session_id,
    uid_t session_uid, guint retry_min_ms, guint retry_max_ms,
    McSessionSupervisorStateFunc state_changed, gpointer user_data,
    GDestroyNotify destroy, GError **error)
{
    if (!session_id || retry_min_ms < 10U || retry_max_ms < retry_min_ms ||
        retry_max_ms > 30000U) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Session supervisor arguments are out of bounds");
        return NULL;
    }
    gchar *name = mc_session_bus_name(session_id, error);
    if (!name) return NULL;
    g_free(name);
    if (geteuid() == 0U || session_uid != geteuid()) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
                            "Session supervisor must run as the session UID");
        return NULL;
    }
    McSessionSupervisor *supervisor = g_try_new0(McSessionSupervisor, 1);
    if (!supervisor) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate session supervisor");
        return NULL;
    }
    g_atomic_ref_count_init(&supervisor->references);
    supervisor->context = g_main_context_ref_thread_default();
    supervisor->session_id = g_strdup(session_id);
    if (!supervisor->session_id) {
        supervisor_unref(supervisor);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to copy session ID");
        return NULL;
    }
    supervisor->session_uid = session_uid;
    supervisor->retry_min_ms = retry_min_ms;
    supervisor->retry_max_ms = retry_max_ms;
    supervisor->retry_delay_ms = retry_min_ms;
    supervisor->state_changed = state_changed;
    supervisor->user_data = user_data;
    supervisor->destroy = destroy;
    begin_connect(supervisor);
    return supervisor;
}

gboolean mc_session_supervisor_is_online(
    const McSessionSupervisor *supervisor)
{
    return supervisor && supervisor->online;
}

void mc_session_supervisor_free(McSessionSupervisor *supervisor)
{
    if (!supervisor) return;
    supervisor->closing = TRUE;
    if (supervisor->connect_cancellable)
        g_cancellable_cancel(supervisor->connect_cancellable);
    if (supervisor->connect_deadline) {
        g_source_destroy(supervisor->connect_deadline);
        g_source_unref(supervisor->connect_deadline);
        supervisor->connect_deadline = NULL;
    }
    if (supervisor->retry_source) {
        g_source_destroy(supervisor->retry_source);
        g_source_unref(supervisor->retry_source);
        supervisor->retry_source = NULL;
        supervisor->retry_source_id = 0U;
    }
    GDBusConnection *connection = supervisor->connection
        ? g_object_ref(supervisor->connection) : NULL;
    drop_service(supervisor);
    if (connection && !g_dbus_connection_is_closed(connection))
        g_dbus_connection_close(connection, NULL, NULL, NULL);
    g_clear_object(&connection);
    supervisor_unref(supervisor);
}
