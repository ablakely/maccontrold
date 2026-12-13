#include "session_service.h"

#include "session_identity.h"
#include "topology_variant.h"

#include <unistd.h>

#define SESSION_OBJECT_PATH "/org/maccontrol/Maccontrold/Session"
#define SESSION_INTERFACE "org.maccontrol.Maccontrold.Session1"
#define ERROR_UNAUTHORIZED "org.maccontrol.Error.Unauthorized"
#define ERROR_UNAVAILABLE "org.maccontrol.Error.ProviderUnavailable"
#define ERROR_INTERNAL "org.maccontrol.Error.Internal"
#define ERROR_LIMITS "org.freedesktop.DBus.Error.LimitsExceeded"
#define SESSION_MAX_PENDING_CALLS 64U

struct _McSessionService {
    gatomicrefcount references;
    GDBusConnection *connection;
    GDBusNodeInfo *introspection;
    gchar *session_id;
    gchar *bus_name;
    uid_t session_uid;
    guint registration_id;
    GVariant *topology;
    gint64 topology_observed_us;
    guint pending_calls;
    gboolean closing;
};

typedef struct {
    McSessionService *service;
    GDBusMethodInvocation *invocation;
    gchar *method_name;
} SessionCall;

static const gchar introspection_xml[] =
    "<node>"
    " <interface name='org.maccontrol.Maccontrold.Session1'>"
    "  <method name='GetVersion'>"
    "   <arg name='daemon_version' type='s' direction='out'/>"
    "   <arg name='api_major' type='s' direction='out'/>"
    "  </method>"
    "  <method name='GetCapabilities'>"
    "   <arg name='capabilities' type='as' direction='out'/>"
    "  </method>"
    "  <method name='GetDisplayTopology'>"
    "   <arg name='topology' type='a{sv}' direction='out'/>"
    "  </method>"
    " </interface>"
    "</node>";

static McSessionService *service_ref(McSessionService *service)
{
    g_atomic_ref_count_inc(&service->references);
    return service;
}

static void service_unref(McSessionService *service)
{
    if (!g_atomic_ref_count_dec(&service->references)) return;
    g_clear_pointer(&service->topology, g_variant_unref);
    g_clear_pointer(&service->introspection, g_dbus_node_info_unref);
    g_clear_object(&service->connection);
    g_free(service->session_id);
    g_free(service->bus_name);
    g_free(service);
}

static void session_call_free(SessionCall *call)
{
    if (call->service->pending_calls > 0U)
        call->service->pending_calls--;
    g_clear_object(&call->invocation);
    g_free(call->method_name);
    service_unref(call->service);
    g_free(call);
}

static gboolean topology_is_fresh(const McSessionService *service,
                                  gint64 now, guint64 *age_out)
{
    if (!service->topology || service->topology_observed_us <= 0 ||
        now < service->topology_observed_us)
        return FALSE;
    guint64 age = (guint64)(now - service->topology_observed_us);
    if (age_out) *age_out = age;
    return age <= MC_SESSION_TOPOLOGY_MAX_AGE_US;
}

static void return_display_topology(McSessionService *service,
                                    GDBusMethodInvocation *invocation)
{
    gint64 now = g_get_monotonic_time();
    guint64 age = 0;
    if (!topology_is_fresh(service, now, &age)) {
        g_dbus_method_invocation_return_dbus_error(invocation,
            ERROR_UNAVAILABLE, "Display topology is unavailable or stale");
        return;
    }
    GVariantDict dictionary;
    g_variant_dict_init(&dictionary, service->topology);
    g_variant_dict_insert(&dictionary, "provider-state", "s", "fresh");
    g_variant_dict_insert(&dictionary, "snapshot-age-usec", "t", age);
    /* g_variant_dict_end() returns a full reference. Pass that reference into
     * the @a{sv} tuple below; ref_sink() here would add a second reference if
     * the returned variant is already non-floating. */
    GVariant *status = g_variant_dict_end(&dictionary);
    if (g_variant_get_size(status) > MC_TOPOLOGY_MAX_RESPONSE_BYTES) {
        g_variant_unref(status);
        g_dbus_method_invocation_return_dbus_error(invocation,
            ERROR_INTERNAL, "Display topology exceeds the response limit");
        return;
    }
    g_dbus_method_invocation_return_value(invocation,
        g_variant_new("(@a{sv})", status));
}

static void credentials_ready(GObject *source, GAsyncResult *result,
                              gpointer data)
{
    SessionCall *call = data;
    McSessionService *service = call->service;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(
        G_DBUS_CONNECTION(source), result, &error);
    if (!reply) {
        g_dbus_method_invocation_return_dbus_error(call->invocation,
            ERROR_UNAUTHORIZED, "Unable to verify D-Bus caller credentials");
        g_clear_error(&error);
        session_call_free(call);
        return;
    }
    guint32 caller_uid = G_MAXUINT32;
    g_variant_get(reply, "(u)", &caller_uid);
    g_variant_unref(reply);
    if (service->closing || caller_uid != service->session_uid) {
        g_dbus_method_invocation_return_dbus_error(call->invocation,
            ERROR_UNAUTHORIZED, "Caller is not authorized for this session");
        session_call_free(call);
        return;
    }
    if (g_str_equal(call->method_name, "GetVersion")) {
        g_dbus_method_invocation_return_value(call->invocation,
            g_variant_new("(ss)", "0.1.0", "1"));
    } else if (g_str_equal(call->method_name, "GetCapabilities")) {
        GVariantBuilder capabilities;
        g_variant_builder_init(&capabilities, G_VARIANT_TYPE("as"));
        if (topology_is_fresh(service, g_get_monotonic_time(), NULL))
            g_variant_builder_add(&capabilities, "s",
                                  "session.display-xrandr-read");
        g_dbus_method_invocation_return_value(call->invocation,
            g_variant_new("(@as)", g_variant_builder_end(&capabilities)));
    } else if (g_str_equal(call->method_name, "GetDisplayTopology")) {
        return_display_topology(service, call->invocation);
    } else {
        g_dbus_method_invocation_return_dbus_error(call->invocation,
            "org.freedesktop.DBus.Error.UnknownMethod",
            "Unsupported session method");
    }
    session_call_free(call);
}

static void method_call(GDBusConnection *connection, const gchar *sender,
    const gchar *object_path, const gchar *interface_name,
    const gchar *method_name, GVariant *parameters,
    GDBusMethodInvocation *invocation, gpointer data)
{
    (void)object_path;
    (void)interface_name;
    (void)parameters;
    McSessionService *service = data;
    if (service->closing || !sender || !g_dbus_is_unique_name(sender)) {
        g_dbus_method_invocation_return_dbus_error(invocation,
            ERROR_UNAUTHORIZED, "D-Bus sender identity is unavailable");
        return;
    }
    if (service->pending_calls >= SESSION_MAX_PENDING_CALLS) {
        g_dbus_method_invocation_return_dbus_error(invocation, ERROR_LIMITS,
            "Too many session requests are awaiting credential checks");
        return;
    }
    SessionCall *call = g_try_new0(SessionCall, 1);
    if (!call) {
        g_dbus_method_invocation_return_dbus_error(invocation,
            ERROR_INTERNAL, "Unable to allocate session request");
        return;
    }
    call->service = service_ref(service);
    service->pending_calls++;
    call->invocation = g_object_ref(invocation);
    call->method_name = g_strdup(method_name);
    if (!call->method_name) {
        g_dbus_method_invocation_return_dbus_error(invocation,
            ERROR_INTERNAL, "Unable to copy session method name");
        session_call_free(call);
        return;
    }
    g_dbus_connection_call(connection, "org.freedesktop.DBus",
        "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "GetConnectionUnixUser", g_variant_new("(s)", sender),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 500, NULL,
        credentials_ready, call);
}

static const GDBusInterfaceVTable interface_vtable = {
    .method_call = method_call,
    .get_property = NULL,
    .set_property = NULL
};

static gboolean request_bus_name(McSessionService *service, GError **error)
{
    GVariant *reply = g_dbus_connection_call_sync(service->connection,
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "RequestName",
        g_variant_new("(su)", service->bus_name, 4U),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, error);
    if (!reply) return FALSE;
    guint32 result = 0;
    g_variant_get(reply, "(u)", &result);
    g_variant_unref(reply);
    if (result == 1U) return TRUE;
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_EXISTS,
                        "Session D-Bus name is already owned");
    return FALSE;
}

McSessionService *mc_session_service_new(GDBusConnection *connection,
    const gchar *session_id, uid_t session_uid, GError **error)
{
    if (!G_IS_DBUS_CONNECTION(connection) || geteuid() == 0U ||
        session_uid != geteuid()) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
                            "Session UID does not match daemon UID");
        return NULL;
    }
    McSessionService *service = g_try_new0(McSessionService, 1);
    if (!service) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate session service");
        return NULL;
    }
    g_atomic_ref_count_init(&service->references);
    service->connection = g_object_ref(connection);
    service->session_uid = session_uid;
    service->session_id = g_strdup(session_id);
    service->bus_name = mc_session_bus_name(session_id, error);
    if (!service->session_id || !service->bus_name) {
        service_unref(service);
        return NULL;
    }
    service->introspection = g_dbus_node_info_new_for_xml(introspection_xml,
                                                           error);
    if (!service->introspection) {
        service_unref(service);
        return NULL;
    }
    if (!request_bus_name(service, error)) {
        service_unref(service);
        return NULL;
    }
    GDBusInterfaceInfo *interface = g_dbus_node_info_lookup_interface(
        service->introspection, SESSION_INTERFACE);
    service->registration_id = g_dbus_connection_register_object(
        connection, SESSION_OBJECT_PATH, interface, &interface_vtable,
        service, NULL, error);
    if (!service->registration_id) {
        GError *release_error = NULL;
        GVariant *release_reply = g_dbus_connection_call_sync(
            connection, "org.freedesktop.DBus",
            "/org/freedesktop/DBus", "org.freedesktop.DBus", "ReleaseName",
            g_variant_new("(s)", service->bus_name), G_VARIANT_TYPE("(u)"),
            G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &release_error);
        g_clear_pointer(&release_reply, g_variant_unref);
        g_clear_error(&release_error);
        service_unref(service);
        return NULL;
    }
    return service;
}

const gchar *mc_session_service_get_bus_name(const McSessionService *service)
{
    return service ? service->bus_name : NULL;
}

gboolean mc_session_service_publish_topology(McSessionService *service,
    GVariant *topology, gint64 observed_monotonic_us, GError **error)
{
    if (!service || service->closing || !topology ||
        !g_variant_is_of_type(topology, G_VARIANT_TYPE("a{sv}")) ||
        observed_monotonic_us <= 0 ||
        g_variant_get_size(topology) > MC_TOPOLOGY_MAX_RESPONSE_BYTES) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Session topology cache value is invalid");
        return FALSE;
    }
    g_clear_pointer(&service->topology, g_variant_unref);
    service->topology = g_variant_ref(topology);
    service->topology_observed_us = observed_monotonic_us;
    return TRUE;
}

void mc_session_service_free(McSessionService *service)
{
    if (!service) return;
    service->closing = TRUE;
    if (service->registration_id) {
        g_dbus_connection_unregister_object(service->connection,
                                             service->registration_id);
        service->registration_id = 0;
    }
    if (g_dbus_connection_is_closed(service->connection)) {
        service_unref(service);
        return;
    }
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_sync(service->connection,
        "org.freedesktop.DBus",
        "/org/freedesktop/DBus", "org.freedesktop.DBus", "ReleaseName",
        g_variant_new("(s)", service->bus_name), G_VARIANT_TYPE("(u)"),
        G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    g_clear_pointer(&reply, g_variant_unref);
    g_clear_error(&error);
    service_unref(service);
}
