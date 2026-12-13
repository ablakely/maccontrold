#include "maccontrold.h"

#include <string.h>

struct mc_service {
    GDBusConnection *connection;
    GDBusNodeInfo *introspection;
    struct mc_platform_roots roots;
    gchar *sysfs_root;
    gchar *proc_root;
    gchar *os_release_path;
    guint registration_id;
    guint refresh_source;
    struct mc_observation *platform_snapshot;
    gchar **capabilities;
    guint8 *graphics_snapshot_data;
    gsize graphics_snapshot_length;
    gint64 graphics_observed_monotonic_us;
    gint64 snapshot_max_age_us;
};

static const gchar introspection_xml[] =
    "<node>"
    " <interface name='org.maccontrol.Maccontrold1'>"
    "  <method name='GetVersion'>"
    "   <arg name='daemon_version' type='s' direction='out'/>"
    "   <arg name='api_major' type='s' direction='out'/>"
    "  </method>"
    "  <method name='GetCapabilities'>"
    "   <arg name='capabilities' type='as' direction='out'/>"
    "  </method>"
    "  <method name='GetPlatform'>"
    "   <arg name='properties' type='a{sv}' direction='out'/>"
    "  </method>"
    "  <method name='GetGraphicsDevices'>"
    "   <arg name='devices' type='a(sa{sv})' direction='out'/>"
    "  </method>"
    "  <method name='GetPowerStatus'>"
    "   <arg name='status' type='a{sv}' direction='out'/>"
    "  </method>"
    " </interface>"
    "</node>";

static void return_power_status(GDBusMethodInvocation *invocation)
{
    GVariantBuilder status;
    g_variant_builder_init(&status, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&status, "{sv}", "provider-available",
                          g_variant_new_boolean(FALSE));
    g_variant_builder_add(&status, "{sv}", "provider-state",
                          g_variant_new_string("unavailable"));
    g_variant_builder_add(&status, "{sv}", "reason",
                          g_variant_new_string("No power provider is registered"));
    g_dbus_method_invocation_return_value(invocation,
        g_variant_new("(@a{sv})", g_variant_builder_end(&status)));
}

static void refresh_platform_snapshot(struct mc_service *service)
{
    GVariant *properties = mc_platform_properties(&service->roots);
    GVariant *capability_variant = mc_platform_capabilities(&service->roots);
    GVariant *graphics_variant = g_variant_ref_sink(
        mc_graphics_devices(&service->roots));
    gboolean graphics_present = g_variant_n_children(graphics_variant) > 0U;
    gsize graphics_length = g_variant_get_size(graphics_variant);
    guint8 *graphics_data = g_try_malloc(MAX(graphics_length, 1U));
    if (graphics_data && graphics_length)
        memcpy(graphics_data, g_variant_get_data(graphics_variant),
               graphics_length);
    g_variant_unref(graphics_variant);
    graphics_present = graphics_present && graphics_data != NULL;
    gsize capability_count = g_variant_n_children(capability_variant);
    gchar **capabilities = g_try_new0(gchar *, capability_count +
                                      (graphics_present ? 2U : 1U));
    if (capabilities) {
        for (gsize i = 0; i < capability_count; i++) {
            GVariant *child = g_variant_get_child_value(capability_variant, i);
            capabilities[i] = g_strdup(g_variant_get_string(child, NULL));
            g_variant_unref(child);
            if (!capabilities[i]) {
                g_strfreev(capabilities);
                capabilities = NULL;
                break;
            }
        }
        if (capabilities && graphics_present)
            capabilities[capability_count] = g_strdup(
                "graphics.drm-enumeration");
        if (capabilities && graphics_present &&
            !capabilities[capability_count]) {
            g_strfreev(capabilities);
            capabilities = NULL;
        }
    }
    g_variant_unref(capability_variant);
    gint64 observed = g_get_monotonic_time();
    (void)mc_observation_update(service->platform_snapshot,
                                properties, observed);
    if (capabilities) {
        g_strfreev(service->capabilities);
        service->capabilities = capabilities;
    }
    if (graphics_data) {
        g_free(service->graphics_snapshot_data);
        service->graphics_snapshot_data = graphics_data;
        service->graphics_snapshot_length = graphics_length;
        service->graphics_observed_monotonic_us = observed;
    }
}

static gboolean refresh_timer(gpointer user_data)
{
    struct mc_service *service = user_data;
    refresh_platform_snapshot(service);
    return G_SOURCE_CONTINUE;
}

static void method_call(GDBusConnection *connection, const gchar *sender,
                        const gchar *object_path, const gchar *interface_name,
                        const gchar *method_name, GVariant *parameters,
                        GDBusMethodInvocation *invocation, gpointer user_data)
{
    (void)connection;
    (void)sender;
    (void)object_path;
    (void)interface_name;
    (void)parameters;
    struct mc_service *service = user_data;
    if (g_strcmp0(method_name, "GetVersion") == 0) {
        g_dbus_method_invocation_return_value(invocation,
            g_variant_new("(ss)", MACCONTROLD_VERSION,
                          MACCONTROLD_API_MAJOR));
    } else if (g_strcmp0(method_name, "GetCapabilities") == 0) {
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("as"));
        for (guint i = 0; service->capabilities && service->capabilities[i]; i++)
            g_variant_builder_add(&builder, "s", service->capabilities[i]);
        g_dbus_method_invocation_return_value(invocation,
            g_variant_new("(@as)", g_variant_builder_end(&builder)));
    } else if (g_strcmp0(method_name, "GetPlatform") == 0) {
        GVariant *snapshot = NULL;
        gint64 age_us = -1;
        enum mc_observation_state snapshot_state = mc_observation_read(
            service->platform_snapshot, g_get_monotonic_time(),
            &snapshot, &age_us);
        GVariantDict platform;
        g_variant_dict_init(&platform, snapshot);
        const gchar *state = snapshot_state == MC_OBSERVATION_FRESH ? "fresh"
            : snapshot_state == MC_OBSERVATION_STALE ? "stale" : "unavailable";
        g_variant_dict_insert(&platform, "snapshot-state", "s", state);
        if (age_us >= 0)
            g_variant_dict_insert(&platform, "snapshot-age-usec", "t",
                                  (guint64)age_us);
        GVariant *properties = g_variant_dict_end(&platform);
        g_clear_pointer(&snapshot, g_variant_unref);
        g_dbus_method_invocation_return_value(invocation,
            g_variant_new("(@a{sv})", properties));
    } else if (g_strcmp0(method_name, "GetGraphicsDevices") == 0) {
        gsize cached_length = service->graphics_snapshot_length;
        guint8 *cached_data = g_try_malloc(MAX(cached_length, 1U));
        if (!cached_data) {
            g_dbus_method_invocation_return_error_literal(invocation,
                G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                "Unable to copy the cached graphics inventory");
            return;
        }
        if (cached_length)
            memcpy(cached_data, service->graphics_snapshot_data,
                   cached_length);
        GVariant *cached = g_variant_ref_sink(g_variant_new_from_data(
            G_VARIANT_TYPE("a(sa{sv})"), cached_data, cached_length, TRUE,
            g_free, cached_data));
        GVariantBuilder devices;
        g_variant_builder_init(&devices, G_VARIANT_TYPE("a(sa{sv})"));
        gint64 now = g_get_monotonic_time();
        gint64 age = now >= service->graphics_observed_monotonic_us
            ? now - service->graphics_observed_monotonic_us : 0;
        const gchar *snapshot_state = age <= service->snapshot_max_age_us
            ? "fresh" : "stale";
        GVariantIter iter;
        const gchar *identifier = NULL;
        GVariant *old_properties = NULL;
        g_variant_iter_init(&iter, cached);
        while (g_variant_iter_next(&iter, "(&s@a{sv})", &identifier,
                                   &old_properties)) {
            GVariantDict properties;
            g_variant_dict_init(&properties, old_properties);
            g_variant_dict_insert(&properties, "snapshot-state", "s",
                                  snapshot_state);
            g_variant_dict_insert(&properties, "snapshot-age-usec", "t",
                                  (guint64)age);
            g_variant_builder_add(&devices, "(s@a{sv})", identifier,
                                  g_variant_dict_end(&properties));
            g_variant_unref(old_properties);
        }
        g_variant_unref(cached);
        g_dbus_method_invocation_return_value(invocation,
            g_variant_new("(@a(sa{sv}))", g_variant_builder_end(&devices)));
    } else if (g_strcmp0(method_name, "GetPowerStatus") == 0) {
        return_power_status(invocation);
    } else {
        g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR,
            G_DBUS_ERROR_UNKNOWN_METHOD, "Unsupported method: %s", method_name);
    }
}

static const GDBusInterfaceVTable interface_vtable = {
    .method_call = method_call
};

const gchar *mc_service_introspection_xml(void)
{
    return introspection_xml;
}

struct mc_service *mc_service_register_with_options(
    GDBusConnection *connection, const struct mc_platform_roots *roots,
    const struct mc_service_options *options, GError **error)
{
    g_return_val_if_fail(G_IS_DBUS_CONNECTION(connection), NULL);
    g_return_val_if_fail(roots != NULL, NULL);
    g_return_val_if_fail(options != NULL, NULL);
    if (options->platform_snapshot_max_age_us <= 0 ||
        options->platform_snapshot_max_age_us >
            (gint64)24 * 60 * 60 * G_USEC_PER_SEC ||
        options->platform_refresh_interval_ms < 100U ||
        options->platform_refresh_interval_ms > 60U * 60U * 1000U) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Platform snapshot age/refresh interval is out of bounds");
        return NULL;
    }
    struct mc_service *service = g_try_new0(struct mc_service, 1);
    if (!service) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate MacControl service state");
        return NULL;
    }
    service->connection = g_object_ref(connection);
    service->platform_snapshot = mc_observation_new(
        options->platform_snapshot_max_age_us);
    service->snapshot_max_age_us = options->platform_snapshot_max_age_us;
    if (!service->platform_snapshot) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate platform snapshot cache");
        goto fail;
    }
    service->sysfs_root = g_strdup(roots->sysfs_root);
    service->proc_root = g_strdup(roots->proc_root);
    service->os_release_path = g_strdup(roots->os_release_path);
    service->roots.sysfs_root = service->sysfs_root;
    service->roots.proc_root = service->proc_root;
    service->roots.os_release_path = service->os_release_path;
    refresh_platform_snapshot(service);
    service->refresh_source = g_timeout_add(
        options->platform_refresh_interval_ms, refresh_timer, service);
    service->introspection = g_dbus_node_info_new_for_xml(introspection_xml,
                                                           error);
    if (!service->introspection) goto fail;
    service->registration_id = g_dbus_connection_register_object(connection,
        MACCONTROLD_OBJECT_PATH, service->introspection->interfaces[0],
        &interface_vtable, service, NULL, error);
    if (!service->registration_id) goto fail;
    return service;
fail:
    mc_service_unregister(service);
    return NULL;
}

struct mc_service *mc_service_register(GDBusConnection *connection,
    const struct mc_platform_roots *roots, GError **error)
{
    const struct mc_service_options defaults = {
        .platform_snapshot_max_age_us = 15 * G_USEC_PER_SEC,
        .platform_refresh_interval_ms = 5000U
    };
    return mc_service_register_with_options(connection, roots, &defaults,
                                             error);
}

void mc_service_unregister(struct mc_service *service)
{
    if (!service) return;
    if (service->registration_id && service->connection)
        g_dbus_connection_unregister_object(service->connection,
                                             service->registration_id);
    if (service->refresh_source) g_source_remove(service->refresh_source);
    g_clear_pointer(&service->platform_snapshot, mc_observation_free);
    g_free(service->graphics_snapshot_data);
    g_strfreev(service->capabilities);
    g_clear_pointer(&service->introspection, g_dbus_node_info_unref);
    g_clear_object(&service->connection);
    g_free(service->sysfs_root);
    g_free(service->proc_root);
    g_free(service->os_release_path);
    g_free(service);
}
