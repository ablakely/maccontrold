#include "maccontrold.h"

#include <string.h>

struct mc_service {
    gatomicrefcount references;
    GDBusConnection *connection;
    GCancellable *provider_cancellable;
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
    gint64 drm_observed_monotonic_us;
    guint8 *switcheroo_snapshot_data;
    gsize switcheroo_snapshot_length;
    gint64 switcheroo_observed_monotonic_us;
    gboolean switcheroo_pending;
    GVariant *upower_snapshot;
    gint64 upower_observed_monotonic_us;
    gboolean upower_pending;
    GVariant *display_snapshot;
    gint64 display_observed_monotonic_us;
    GVariant *power_profile_snapshot;
    gint64 power_profile_observed_monotonic_us;
    gboolean power_profile_pending;
    GVariant *cpu_power_snapshot;
    gint64 cpu_power_observed_monotonic_us;
    GVariant *battery_threshold_snapshot;
    gint64 battery_threshold_observed_monotonic_us;
    GVariant *policy_services_snapshot;
    gint64 policy_services_observed_monotonic_us;
    gboolean policy_services_pending;
    gboolean closing;
    gint64 snapshot_max_age_us;
};

static struct mc_service *service_ref(struct mc_service *service)
{
    g_atomic_ref_count_inc(&service->references);
    return service;
}

static void service_unref(struct mc_service *service)
{
    if (!g_atomic_ref_count_dec(&service->references)) return;
    g_clear_pointer(&service->platform_snapshot, mc_observation_free);
    g_free(service->graphics_snapshot_data);
    g_free(service->switcheroo_snapshot_data);
    g_clear_pointer(&service->upower_snapshot, g_variant_unref);
    g_clear_pointer(&service->display_snapshot, g_variant_unref);
    g_clear_pointer(&service->power_profile_snapshot, g_variant_unref);
    g_clear_pointer(&service->cpu_power_snapshot, g_variant_unref);
    g_clear_pointer(&service->battery_threshold_snapshot, g_variant_unref);
    g_clear_pointer(&service->policy_services_snapshot, g_variant_unref);
    g_strfreev(service->capabilities);
    g_clear_pointer(&service->introspection, g_dbus_node_info_unref);
    g_clear_object(&service->provider_cancellable);
    g_clear_object(&service->connection);
    g_free(service->sysfs_root);
    g_free(service->proc_root);
    g_free(service->os_release_path);
    g_free(service);
}

static void query_switcheroo(struct mc_service *service);
static void query_upower(struct mc_service *service);
static void query_power_profiles(struct mc_service *service);
static void query_policy_services(struct mc_service *service);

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
    "  <method name='GetDisplayStatus'>"
    "   <arg name='status' type='a{sv}' direction='out'/>"
    "  </method>"
    "  <method name='GetPowerProfileStatus'>"
    "   <arg name='status' type='a{sv}' direction='out'/>"
    "  </method>"
    "  <method name='GetCpuPowerStatus'>"
    "   <arg name='status' type='a{sv}' direction='out'/>"
    "  </method>"
    "  <method name='GetPolicyOwnershipStatus'>"
    "   <arg name='status' type='a{sv}' direction='out'/>"
    "  </method>"
    " </interface>"
    "</node>";

static void return_power_status(struct mc_service *service,
                                GDBusMethodInvocation *invocation)
{
    GVariantBuilder status;
    g_variant_builder_init(&status, G_VARIANT_TYPE("a{sv}"));
    gint64 now = g_get_monotonic_time();
    gint64 age = service->upower_observed_monotonic_us > 0 &&
        now >= service->upower_observed_monotonic_us
        ? now - service->upower_observed_monotonic_us : -1;
    gboolean fresh = service->upower_snapshot && age >= 0 &&
        age <= service->snapshot_max_age_us;
    if (service->upower_snapshot) {
        GVariantIter iter;
        const gchar *key = NULL;
        GVariant *value = NULL;
        g_variant_iter_init(&iter, service->upower_snapshot);
        while (g_variant_iter_next(&iter, "{&sv}", &key, &value)) {
            if (g_strcmp0(key, "provider-state") == 0) {
                g_variant_unref(value);
                value = g_variant_new_string(fresh ? "fresh" : "stale");
                g_variant_ref_sink(value);
            }
            g_variant_builder_add(&status, "{sv}", key, value);
            g_variant_unref(value);
        }
    } else {
        g_variant_builder_add(&status, "{sv}", "provider-available",
                              g_variant_new_boolean(FALSE));
        g_variant_builder_add(&status, "{sv}", "provider-state",
                              g_variant_new_string("unavailable"));
        g_variant_builder_add(&status, "{sv}", "battery-data-state",
                              g_variant_new_string("unavailable"));
    }
    if (age >= 0)
        g_variant_builder_add(&status, "{sv}", "snapshot-age-usec",
                              g_variant_new_uint64((guint64)age));
    gint64 threshold_age =
        service->battery_threshold_observed_monotonic_us > 0 &&
        now >= service->battery_threshold_observed_monotonic_us
        ? now - service->battery_threshold_observed_monotonic_us : -1;
    gboolean threshold_available = service->battery_threshold_snapshot &&
        g_variant_n_children(service->battery_threshold_snapshot) > 0U;
    gboolean threshold_fresh = threshold_available && threshold_age >= 0 &&
        threshold_age <= service->snapshot_max_age_us;
    if (service->battery_threshold_snapshot)
        g_variant_builder_add(&status, "{sv}", "charge-thresholds",
                              service->battery_threshold_snapshot);
    g_variant_builder_add(&status, "{sv}", "charge-threshold-provider-state",
        g_variant_new_string(!threshold_available ? "unavailable"
            : threshold_fresh ? "fresh" : "stale"));
    if (threshold_age >= 0)
        g_variant_builder_add(&status, "{sv}",
            "charge-threshold-snapshot-age-usec",
            g_variant_new_uint64((guint64)threshold_age));
    g_dbus_method_invocation_return_value(invocation,
        g_variant_new("(@a{sv})", g_variant_builder_end(&status)));
}

static void return_policy_services_status(struct mc_service *service,
                                          GDBusMethodInvocation *invocation)
{
    GVariantBuilder status;
    g_variant_builder_init(&status, G_VARIANT_TYPE("a{sv}"));
    gint64 now = g_get_monotonic_time();
    gint64 age = service->policy_services_observed_monotonic_us > 0 &&
        now >= service->policy_services_observed_monotonic_us
        ? now - service->policy_services_observed_monotonic_us : -1;
    gboolean fresh = service->policy_services_snapshot && age >= 0 &&
        age <= service->snapshot_max_age_us;
    if (service->policy_services_snapshot) {
        GVariantIter iter;
        const gchar *key = NULL;
        GVariant *value = NULL;
        g_variant_iter_init(&iter, service->policy_services_snapshot);
        while (g_variant_iter_next(&iter, "{&sv}", &key, &value)) {
            if (g_strcmp0(key, "provider-state") == 0) {
                g_variant_unref(value);
                value = g_variant_ref_sink(g_variant_new_string(
                    fresh ? "fresh" : "stale"));
            }
            g_variant_builder_add(&status, "{sv}", key, value);
            g_variant_unref(value);
        }
    } else {
        g_variant_builder_add(&status, "{sv}", "provider-available",
                              g_variant_new_boolean(FALSE));
        g_variant_builder_add(&status, "{sv}", "provider-state",
                              g_variant_new_string("unavailable"));
        g_variant_builder_add(&status, "{sv}", "coverage",
                              g_variant_new_string("known-systemd-units-only"));
        g_variant_builder_add(&status, "{sv}", "owner-attribution",
                              g_variant_new_string("not-provided-by-systemd"));
    }
    if (age >= 0)
        g_variant_builder_add(&status, "{sv}", "snapshot-age-usec",
                              g_variant_new_uint64((guint64)age));
    g_dbus_method_invocation_return_value(invocation,
        g_variant_new("(@a{sv})", g_variant_builder_end(&status)));
}

static void refresh_platform_snapshot(struct mc_service *service)
{
    GVariant *properties = mc_platform_properties(&service->roots);
    GVariant *capability_variant = mc_platform_capabilities(&service->roots);
    GVariant *display_capability_variant = NULL;
    GVariant *display_variant = mc_display_status(&service->roots,
                                                   &display_capability_variant);
    GVariant *cpu_capability_variant = NULL;
    GVariant *cpu_power_variant = mc_cpu_power_status(&service->roots,
                                                       &cpu_capability_variant);
    GVariant *battery_threshold_capability_variant = NULL;
    GVariant *battery_threshold_variant = mc_battery_threshold_status(
        &service->roots, &battery_threshold_capability_variant);
    GVariant *drm_devices = g_variant_ref_sink(mc_graphics_devices(&service->roots));
    gboolean drm_present = g_variant_n_children(drm_devices) > 0U;
    GVariantBuilder graphics_builder;
    g_variant_builder_init(&graphics_builder, G_VARIANT_TYPE("a(sa{sv})"));
    GVariantIter device_iter;
    const gchar *device_id = NULL;
    GVariant *device_properties = NULL;
    g_variant_iter_init(&device_iter, drm_devices);
    while (g_variant_iter_next(&device_iter, "(&s@a{sv})", &device_id,
                               &device_properties)) {
        g_variant_builder_add(&graphics_builder, "(s@a{sv})", device_id,
                              device_properties);
        g_variant_unref(device_properties);
    }
    g_variant_unref(drm_devices);
    gint64 now = g_get_monotonic_time();
    gboolean switcheroo_fresh = service->switcheroo_observed_monotonic_us > 0 &&
        now >= service->switcheroo_observed_monotonic_us &&
        now - service->switcheroo_observed_monotonic_us <=
            service->snapshot_max_age_us;
    gboolean switcheroo_devices_present = FALSE;
    if (service->switcheroo_snapshot_data &&
        service->switcheroo_snapshot_length > 0U) {
        guint8 *switcheroo_copy = g_try_malloc(service->switcheroo_snapshot_length);
        if (switcheroo_copy) {
            memcpy(switcheroo_copy, service->switcheroo_snapshot_data,
                   service->switcheroo_snapshot_length);
            GVariant *switcheroo_devices = g_variant_ref_sink(g_variant_new_from_data(
                G_VARIANT_TYPE("a(sa{sv})"), switcheroo_copy,
                service->switcheroo_snapshot_length, TRUE, g_free,
                switcheroo_copy));
            GVariantIter switcheroo_iter;
            g_variant_iter_init(&switcheroo_iter, switcheroo_devices);
            while (g_variant_iter_next(&switcheroo_iter, "(&s@a{sv})",
                                       &device_id, &device_properties)) {
                g_variant_builder_add(&graphics_builder, "(s@a{sv})",
                                      device_id, device_properties);
                g_variant_unref(device_properties);
                switcheroo_devices_present = TRUE;
            }
            g_variant_unref(switcheroo_devices);
        }
    }
    GVariant *graphics_variant = g_variant_ref_sink(
        g_variant_builder_end(&graphics_builder));
    gsize graphics_length = g_variant_get_size(graphics_variant);
    guint8 *graphics_data = g_try_malloc(MAX(graphics_length, 1U));
    if (graphics_data && graphics_length)
        memcpy(graphics_data, g_variant_get_data(graphics_variant), graphics_length);
    g_variant_unref(graphics_variant);
    gboolean switcheroo_present = switcheroo_devices_present &&
                                  switcheroo_fresh;
    gboolean upower_fresh = service->upower_snapshot &&
        service->upower_observed_monotonic_us > 0 &&
        now >= service->upower_observed_monotonic_us &&
        now - service->upower_observed_monotonic_us <=
            service->snapshot_max_age_us;
    gboolean profile_fresh = service->power_profile_snapshot &&
        service->power_profile_observed_monotonic_us > 0 &&
        now >= service->power_profile_observed_monotonic_us &&
        now - service->power_profile_observed_monotonic_us <=
            service->snapshot_max_age_us;
    gboolean policy_services_fresh = service->policy_services_snapshot &&
        service->policy_services_observed_monotonic_us > 0 &&
        now >= service->policy_services_observed_monotonic_us &&
        now - service->policy_services_observed_monotonic_us <=
            service->snapshot_max_age_us;
    gsize capability_count = g_variant_n_children(capability_variant);
    gsize graphics_capability_count = (drm_present ? 1U : 0U) +
                                      (switcheroo_present ? 1U : 0U);
    gsize extra_capability_count = (upower_fresh ? 1U : 0U) +
                                   (profile_fresh ? 1U : 0U) +
                                   (policy_services_fresh ? 1U : 0U);
    gsize display_capability_count =
        g_variant_n_children(display_capability_variant);
    gsize cpu_capability_count = g_variant_n_children(cpu_capability_variant);
    gsize battery_capability_count =
        g_variant_n_children(battery_threshold_capability_variant);
    gchar **capabilities = g_try_new0(gchar *, capability_count +
        graphics_capability_count + extra_capability_count +
        display_capability_count + cpu_capability_count +
        battery_capability_count + 1U);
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
        gsize next_capability = capability_count;
        if (capabilities && drm_present)
            capabilities[next_capability++] = g_strdup(
                "graphics.drm-enumeration");
        if (capabilities && drm_present &&
            !capabilities[next_capability - 1U]) {
            g_strfreev(capabilities);
            capabilities = NULL;
        }
        if (capabilities && switcheroo_present)
            capabilities[next_capability++] = g_strdup(
                "graphics.switcheroo-launch-metadata");
        if (capabilities && switcheroo_present &&
            !capabilities[next_capability - 1U]) {
            g_strfreev(capabilities);
            capabilities = NULL;
        }
        if (capabilities && upower_fresh)
            capabilities[next_capability++] = g_strdup("power.upower-status");
        if (capabilities && upower_fresh &&
            !capabilities[next_capability - 1U]) {
            g_strfreev(capabilities);
            capabilities = NULL;
        }
        if (capabilities && profile_fresh)
            capabilities[next_capability++] = g_strdup(
                "power.profile-readback");
        if (capabilities && profile_fresh &&
            !capabilities[next_capability - 1U]) {
            g_strfreev(capabilities);
            capabilities = NULL;
        }
        if (capabilities && policy_services_fresh)
            capabilities[next_capability++] = g_strdup(
                "power.policy-service-diagnostics");
        if (capabilities && policy_services_fresh &&
            !capabilities[next_capability - 1U]) {
            g_strfreev(capabilities);
            capabilities = NULL;
        }
        for (gsize i = 0; capabilities && i < display_capability_count; i++) {
            GVariant *child = g_variant_get_child_value(
                display_capability_variant, i);
            capabilities[next_capability] =
                g_strdup(g_variant_get_string(child, NULL));
            g_variant_unref(child);
            if (!capabilities[next_capability]) {
                g_strfreev(capabilities);
                capabilities = NULL;
                break;
            }
            next_capability++;
        }
        for (gsize i = 0; capabilities && i < cpu_capability_count; i++) {
            GVariant *child = g_variant_get_child_value(
                cpu_capability_variant, i);
            capabilities[next_capability] =
                g_strdup(g_variant_get_string(child, NULL));
            g_variant_unref(child);
            if (!capabilities[next_capability]) {
                g_strfreev(capabilities);
                capabilities = NULL;
                break;
            }
            next_capability++;
        }
        for (gsize i = 0; capabilities && i < battery_capability_count; i++) {
            GVariant *child = g_variant_get_child_value(
                battery_threshold_capability_variant, i);
            capabilities[next_capability] =
                g_strdup(g_variant_get_string(child, NULL));
            g_variant_unref(child);
            if (!capabilities[next_capability]) {
                g_strfreev(capabilities);
                capabilities = NULL;
                break;
            }
            next_capability++;
        }
    }
    g_variant_unref(capability_variant);
    g_variant_unref(display_capability_variant);
    g_variant_unref(cpu_capability_variant);
    g_variant_unref(battery_threshold_capability_variant);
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
        service->drm_observed_monotonic_us = observed;
    }
    if (display_variant) {
        g_clear_pointer(&service->display_snapshot, g_variant_unref);
        service->display_snapshot = g_variant_ref_sink(display_variant);
        service->display_observed_monotonic_us = observed;
    }
    if (cpu_power_variant) {
        g_clear_pointer(&service->cpu_power_snapshot, g_variant_unref);
        service->cpu_power_snapshot = g_variant_ref_sink(cpu_power_variant);
        service->cpu_power_observed_monotonic_us = observed;
    }
    if (battery_threshold_variant) {
        g_clear_pointer(&service->battery_threshold_snapshot, g_variant_unref);
        service->battery_threshold_snapshot =
            g_variant_ref_sink(battery_threshold_variant);
        service->battery_threshold_observed_monotonic_us = observed;
    }
}

static gboolean refresh_timer(gpointer user_data)
{
    struct mc_service *service = user_data;
    if (service->closing) return G_SOURCE_REMOVE;
    refresh_platform_snapshot(service);
    query_switcheroo(service);
    query_upower(service);
    query_power_profiles(service);
    query_policy_services(service);
    return G_SOURCE_CONTINUE;
}

static void switcheroo_properties_done(GObject *source, GAsyncResult *result,
                                       gpointer user_data)
{
    struct mc_service *service = user_data;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),
                                                    result, &error);
    service->switcheroo_pending = FALSE;
    if (!service->closing && reply) {
        GVariant *properties = g_variant_get_child_value(reply, 0U);
        GVariant *devices = mc_switcheroo_devices(properties, &error);
        g_variant_unref(properties);
        if (devices) {
            devices = g_variant_ref_sink(devices);
            gsize length = g_variant_get_size(devices);
            guint8 *data = g_try_malloc(MAX(length, 1U));
            if (data) {
                if (length)
                    memcpy(data, g_variant_get_data(devices), length);
                g_free(service->switcheroo_snapshot_data);
                service->switcheroo_snapshot_data = data;
                service->switcheroo_snapshot_length = length;
                service->switcheroo_observed_monotonic_us =
                    g_get_monotonic_time();
                refresh_platform_snapshot(service);
            }
            g_variant_unref(devices);
        }
    }
    if (error) {
        g_debug("switcheroo-control observation unavailable: %s",
                error->message);
        g_error_free(error);
    }
    g_clear_pointer(&reply, g_variant_unref);
    service_unref(service);
}

static void switcheroo_name_owner_done(GObject *source, GAsyncResult *result,
                                       gpointer user_data)
{
    struct mc_service *service = user_data;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),
                                                    result, &error);
    gboolean has_owner = FALSE;
    if (reply) g_variant_get(reply, "(b)", &has_owner);
    g_clear_pointer(&reply, g_variant_unref);
    if (!service->closing && !error && has_owner) {
        g_dbus_connection_call(service->connection,
            "net.hadess.SwitcherooControl", "/net/hadess/SwitcherooControl",
            "org.freedesktop.DBus.Properties", "GetAll",
            g_variant_new("(s)", "net.hadess.SwitcherooControl"),
            G_VARIANT_TYPE("(a{sv})"), G_DBUS_CALL_FLAGS_NO_AUTO_START,
            750, service->provider_cancellable,
            switcheroo_properties_done, service);
        g_clear_error(&error);
        return;
    }
    service->switcheroo_pending = FALSE;
    if (error) {
        g_debug("switcheroo-control owner lookup unavailable: %s",
                error->message);
        g_error_free(error);
    }
    service_unref(service);
}

static void query_switcheroo(struct mc_service *service)
{
    if (service->closing || service->switcheroo_pending ||
        g_dbus_connection_is_closed(service->connection)) return;
    service->switcheroo_pending = TRUE;
    g_dbus_connection_call(service->connection, "org.freedesktop.DBus",
        "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner",
        g_variant_new("(s)", "net.hadess.SwitcherooControl"),
        G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, 250,
        service->provider_cancellable,
        switcheroo_name_owner_done, service_ref(service));
}

struct upower_request {
    struct mc_service *service;
    GVariant *root_properties;
};

static void upower_request_free(struct upower_request *request)
{
    if (!request) return;
    g_clear_pointer(&request->root_properties, g_variant_unref);
    service_unref(request->service);
    g_free(request);
}

static void upower_request_finish(struct upower_request *request,
                                  GVariant *device_properties,
                                  GError *error)
{
    struct mc_service *service = request->service;
    if (!service->closing && !error && request->root_properties) {
        GVariant *status = mc_upower_status(request->root_properties,
                                            device_properties, &error);
        if (status) {
            status = g_variant_ref_sink(status);
            g_clear_pointer(&service->upower_snapshot, g_variant_unref);
            service->upower_snapshot = status;
            service->upower_observed_monotonic_us = g_get_monotonic_time();
            refresh_platform_snapshot(service);
        }
    }
    if (error) {
        g_debug("UPower observation unavailable: %s", error->message);
        g_error_free(error);
    }
    service->upower_pending = FALSE;
    upower_request_free(request);
}

static void upower_device_properties_done(GObject *source,
                                          GAsyncResult *result,
                                          gpointer user_data)
{
    struct upower_request *request = user_data;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),
                                                    result, &error);
    GVariant *properties = reply ? g_variant_get_child_value(reply, 0U) : NULL;
    upower_request_finish(request, properties, error);
    g_clear_pointer(&properties, g_variant_unref);
    g_clear_pointer(&reply, g_variant_unref);
}

static void upower_root_properties_done(GObject *source, GAsyncResult *result,
                                        gpointer user_data)
{
    struct upower_request *request = user_data;
    struct mc_service *service = request->service;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),
                                                    result, &error);
    request->root_properties = reply
        ? g_variant_get_child_value(reply, 0U) : NULL;
    g_clear_pointer(&reply, g_variant_unref);
    const gchar *device_path = NULL;
    GVariant *device = request->root_properties
        ? g_variant_lookup_value(request->root_properties, "DisplayDevice",
                                 G_VARIANT_TYPE_OBJECT_PATH) : NULL;
    if (device) g_variant_get(device, "&o", &device_path);
    if (!service->closing && !error && device_path &&
        g_strcmp0(device_path, "/") != 0) {
        g_dbus_connection_call(service->connection, "org.freedesktop.UPower",
            device_path, "org.freedesktop.DBus.Properties", "GetAll",
            g_variant_new("(s)", "org.freedesktop.UPower.Device"),
            G_VARIANT_TYPE("(a{sv})"), G_DBUS_CALL_FLAGS_NO_AUTO_START,
            750, service->provider_cancellable,
            upower_device_properties_done, request);
        g_clear_pointer(&device, g_variant_unref);
        g_clear_pointer(&error, g_error_free);
        return;
    }
    if (device && g_strcmp0(device_path, "/") == 0) {
        g_variant_unref(device);
        device = NULL;
    }
    upower_request_finish(request, NULL, error);
    g_clear_pointer(&device, g_variant_unref);
}

static void upower_name_owner_done(GObject *source, GAsyncResult *result,
                                   gpointer user_data)
{
    struct upower_request *request = user_data;
    struct mc_service *service = request->service;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),
                                                    result, &error);
    gboolean has_owner = FALSE;
    if (reply) g_variant_get(reply, "(b)", &has_owner);
    g_clear_pointer(&reply, g_variant_unref);
    if (!service->closing && !error && has_owner) {
        g_dbus_connection_call(service->connection, "org.freedesktop.UPower",
            "/org/freedesktop/UPower", "org.freedesktop.DBus.Properties",
            "GetAll", g_variant_new("(s)", "org.freedesktop.UPower"),
            G_VARIANT_TYPE("(a{sv})"), G_DBUS_CALL_FLAGS_NO_AUTO_START, 750,
            service->provider_cancellable, upower_root_properties_done, request);
        g_clear_error(&error);
        return;
    }
    service->upower_pending = FALSE;
    if (error) {
        g_debug("UPower owner lookup unavailable: %s", error->message);
        g_error_free(error);
    }
    upower_request_free(request);
}

static void query_upower(struct mc_service *service)
{
    if (service->closing || service->upower_pending ||
        g_dbus_connection_is_closed(service->connection)) return;
    struct upower_request *request = g_try_new0(struct upower_request, 1);
    if (!request) return;
    request->service = service_ref(service);
    service->upower_pending = TRUE;
    g_dbus_connection_call(service->connection, "org.freedesktop.DBus",
        "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner",
        g_variant_new("(s)", "org.freedesktop.UPower"), G_VARIANT_TYPE("(b)"),
        G_DBUS_CALL_FLAGS_NONE, 250, service->provider_cancellable,
        upower_name_owner_done, request);
}

struct power_profile_request {
    struct mc_service *service;
    guint candidate;
};

static const gchar *power_profile_bus_name(guint candidate)
{
    return candidate == 0U ? "org.freedesktop.UPower.PowerProfiles"
                           : "net.hadess.PowerProfiles";
}

static const gchar *power_profile_object_path(guint candidate)
{
    return candidate == 0U ? "/org/freedesktop/UPower/PowerProfiles"
                           : "/net/hadess/PowerProfiles";
}

static const gchar *power_profile_interface(guint candidate)
{
    return candidate == 0U ? "org.freedesktop.UPower.PowerProfiles"
                           : "net.hadess.PowerProfiles";
}

static void power_profile_request_finish(struct power_profile_request *request,
                                         GVariant *properties,
                                         GError *error)
{
    struct mc_service *service = request->service;
    if (!service->closing && !error && properties) {
        GVariant *status = mc_power_profiles_status(properties, &error);
        if (status) {
            status = g_variant_ref_sink(status);
            g_clear_pointer(&service->power_profile_snapshot, g_variant_unref);
            service->power_profile_snapshot = status;
            service->power_profile_observed_monotonic_us =
                g_get_monotonic_time();
            refresh_platform_snapshot(service);
        }
    }
    if (error) {
        g_debug("power profile provider unavailable: %s", error->message);
        g_error_free(error);
    }
    service->power_profile_pending = FALSE;
    service_unref(service);
    g_free(request);
}

static void power_profile_properties_done(GObject *source,
                                          GAsyncResult *result,
                                          gpointer user_data)
{
    struct power_profile_request *request = user_data;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),
                                                    result, &error);
    GVariant *properties = reply ? g_variant_get_child_value(reply, 0U) : NULL;
    power_profile_request_finish(request, properties, error);
    g_clear_pointer(&properties, g_variant_unref);
    g_clear_pointer(&reply, g_variant_unref);
}

static void power_profile_query_owner(struct power_profile_request *request);

static void power_profile_owner_done(GObject *source, GAsyncResult *result,
                                     gpointer user_data)
{
    struct power_profile_request *request = user_data;
    struct mc_service *service = request->service;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),
                                                    result, &error);
    gboolean has_owner = FALSE;
    if (reply) g_variant_get(reply, "(b)", &has_owner);
    g_clear_pointer(&reply, g_variant_unref);
    if (!service->closing && !error && has_owner) {
        g_dbus_connection_call(service->connection,
            power_profile_bus_name(request->candidate),
            power_profile_object_path(request->candidate),
            "org.freedesktop.DBus.Properties", "GetAll",
            g_variant_new("(s)", power_profile_interface(request->candidate)),
            G_VARIANT_TYPE("(a{sv})"), G_DBUS_CALL_FLAGS_NO_AUTO_START, 750,
            service->provider_cancellable, power_profile_properties_done,
            request);
        return;
    }
    if (!service->closing && !error && request->candidate == 0U) {
        request->candidate = 1U;
        power_profile_query_owner(request);
        return;
    }
    if (error) {
        g_debug("power profile owner lookup unavailable: %s", error->message);
        g_error_free(error);
    }
    power_profile_request_finish(request, NULL, NULL);
}

static void power_profile_query_owner(struct power_profile_request *request)
{
    struct mc_service *service = request->service;
    g_dbus_connection_call(service->connection, "org.freedesktop.DBus",
        "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner",
        g_variant_new("(s)", power_profile_bus_name(request->candidate)),
        G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, 250,
        service->provider_cancellable, power_profile_owner_done, request);
}

static void query_power_profiles(struct mc_service *service)
{
    if (service->closing || service->power_profile_pending ||
        g_dbus_connection_is_closed(service->connection)) return;
    struct power_profile_request *request =
        g_try_new0(struct power_profile_request, 1);
    if (!request) return;
    request->service = service_ref(service);
    service->power_profile_pending = TRUE;
    power_profile_query_owner(request);
}

struct policy_services_request {
    struct mc_service *service;
};

static void policy_services_done(GObject *source, GAsyncResult *result,
                                 gpointer user_data)
{
    struct policy_services_request *request = user_data;
    struct mc_service *service = request->service;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(
        G_DBUS_CONNECTION(source), result, &error);
    GVariant *units = reply
        ? g_variant_get_child_value(reply, 0U) : NULL;
    if (!service->closing && units) {
        GVariant *status = mc_policy_services_status(units, &error);
        if (status) {
            g_clear_pointer(&service->policy_services_snapshot, g_variant_unref);
            service->policy_services_snapshot = g_variant_ref_sink(status);
            service->policy_services_observed_monotonic_us =
                g_get_monotonic_time();
            refresh_platform_snapshot(service);
        }
    }
    if (error) {
        g_debug("systemd policy service discovery unavailable: %s",
                error->message);
        g_error_free(error);
    }
    g_clear_pointer(&units, g_variant_unref);
    g_clear_pointer(&reply, g_variant_unref);
    service->policy_services_pending = FALSE;
    service_unref(service);
    g_free(request);
}

static void query_policy_services(struct mc_service *service)
{
    if (service->closing || service->policy_services_pending ||
        g_dbus_connection_is_closed(service->connection)) return;
    struct policy_services_request *request =
        g_try_new0(struct policy_services_request, 1);
    if (!request) return;
    request->service = service_ref(service);
    service->policy_services_pending = TRUE;
    g_dbus_connection_call(service->connection, "org.freedesktop.systemd1",
        "/org/freedesktop/systemd1", "org.freedesktop.systemd1.Manager",
        "ListUnits", NULL, G_VARIANT_TYPE("(a(ssssssouso))"),
        G_DBUS_CALL_FLAGS_NO_AUTO_START, 750,
        service->provider_cancellable, policy_services_done, request);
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
        GVariantIter iter;
        const gchar *identifier = NULL;
        GVariant *old_properties = NULL;
        g_variant_iter_init(&iter, cached);
        while (g_variant_iter_next(&iter, "(&s@a{sv})", &identifier,
                                   &old_properties)) {
            GVariantDict properties;
            g_variant_dict_init(&properties, old_properties);
            gboolean is_switcheroo = g_str_has_prefix(identifier, "switcheroo:");
            gint64 observed = is_switcheroo
                ? service->switcheroo_observed_monotonic_us
                : service->drm_observed_monotonic_us;
            gint64 age = observed > 0 && now >= observed ? now - observed : 0;
            const gchar *snapshot_state = observed > 0 &&
                age <= service->snapshot_max_age_us ? "fresh" : "stale";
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
        return_power_status(service, invocation);
    } else if (g_strcmp0(method_name, "GetDisplayStatus") == 0) {
        gint64 now = g_get_monotonic_time();
        gint64 age = service->display_observed_monotonic_us > 0 &&
            now >= service->display_observed_monotonic_us
            ? now - service->display_observed_monotonic_us : -1;
        GVariantBuilder status;
        g_variant_builder_init(&status, G_VARIANT_TYPE("a{sv}"));
        if (service->display_snapshot) {
            GVariantIter iter;
            const gchar *key = NULL;
            GVariant *value = NULL;
            g_variant_iter_init(&iter, service->display_snapshot);
            while (g_variant_iter_next(&iter, "{&sv}", &key, &value)) {
                g_variant_builder_add(&status, "{sv}", key, value);
                g_variant_unref(value);
            }
        }
        const gchar *state = age < 0 ? "unavailable"
            : age <= service->snapshot_max_age_us ? "fresh" : "stale";
        g_variant_builder_add(&status, "{sv}", "snapshot-state",
                              g_variant_new_string(state));
        if (age >= 0)
            g_variant_builder_add(&status, "{sv}", "snapshot-age-usec",
                                  g_variant_new_uint64((guint64)age));
        g_dbus_method_invocation_return_value(invocation,
            g_variant_new("(@a{sv})", g_variant_builder_end(&status)));
    } else if (g_strcmp0(method_name, "GetPowerProfileStatus") == 0) {
        gint64 now = g_get_monotonic_time();
        gint64 age = service->power_profile_observed_monotonic_us > 0 &&
            now >= service->power_profile_observed_monotonic_us
            ? now - service->power_profile_observed_monotonic_us : -1;
        gboolean fresh = service->power_profile_snapshot && age >= 0 &&
            age <= service->snapshot_max_age_us;
        GVariantBuilder status;
        g_variant_builder_init(&status, G_VARIANT_TYPE("a{sv}"));
        if (service->power_profile_snapshot) {
            GVariantIter iter;
            const gchar *key = NULL;
            GVariant *value = NULL;
            g_variant_iter_init(&iter, service->power_profile_snapshot);
            while (g_variant_iter_next(&iter, "{&sv}", &key, &value)) {
                if (g_strcmp0(key, "provider-state") == 0) {
                    g_variant_unref(value);
                    value = g_variant_new_string(fresh ? "fresh" : "stale");
                    g_variant_ref_sink(value);
                }
                g_variant_builder_add(&status, "{sv}", key, value);
                g_variant_unref(value);
            }
        } else {
            g_variant_builder_add(&status, "{sv}", "provider-available",
                                  g_variant_new_boolean(FALSE));
            g_variant_builder_add(&status, "{sv}", "provider-state",
                                  g_variant_new_string("unavailable"));
        }
        if (age >= 0)
            g_variant_builder_add(&status, "{sv}", "snapshot-age-usec",
                                  g_variant_new_uint64((guint64)age));
        g_dbus_method_invocation_return_value(invocation,
            g_variant_new("(@a{sv})", g_variant_builder_end(&status)));
    } else if (g_strcmp0(method_name, "GetCpuPowerStatus") == 0) {
        gint64 now = g_get_monotonic_time();
        gint64 age = service->cpu_power_observed_monotonic_us > 0 &&
            now >= service->cpu_power_observed_monotonic_us
            ? now - service->cpu_power_observed_monotonic_us : -1;
        GVariantBuilder status;
        g_variant_builder_init(&status, G_VARIANT_TYPE("a{sv}"));
        gboolean provider_available = FALSE;
        if (service->cpu_power_snapshot) {
            (void)g_variant_lookup(service->cpu_power_snapshot,
                "provider-available", "b", &provider_available);
            GVariantIter iter;
            const gchar *key = NULL;
            GVariant *value = NULL;
            g_variant_iter_init(&iter, service->cpu_power_snapshot);
            while (g_variant_iter_next(&iter, "{&sv}", &key, &value)) {
                g_variant_builder_add(&status, "{sv}", key, value);
                g_variant_unref(value);
            }
        }
        const gchar *state = !provider_available ? "unavailable"
            : age < 0 ? "unavailable"
            : age <= service->snapshot_max_age_us ? "fresh" : "stale";
        g_variant_builder_add(&status, "{sv}", "provider-state",
                              g_variant_new_string(state));
        if (age >= 0)
            g_variant_builder_add(&status, "{sv}", "snapshot-age-usec",
                                  g_variant_new_uint64((guint64)age));
        g_dbus_method_invocation_return_value(invocation,
            g_variant_new("(@a{sv})", g_variant_builder_end(&status)));
    } else if (g_strcmp0(method_name, "GetPolicyOwnershipStatus") == 0) {
        return_policy_services_status(service, invocation);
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
    g_atomic_ref_count_init(&service->references);
    service->connection = g_object_ref(connection);
    service->provider_cancellable = g_cancellable_new();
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
    query_switcheroo(service);
    query_upower(service);
    query_power_profiles(service);
    query_policy_services(service);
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
    if (service->closing) return;
    service->closing = TRUE;
    if (service->refresh_source) {
        g_source_remove(service->refresh_source);
        service->refresh_source = 0U;
    }
    if (service->registration_id && service->connection)
        g_dbus_connection_unregister_object(service->connection,
                                             service->registration_id);
    service->registration_id = 0U;
    g_cancellable_cancel(service->provider_cancellable);
    while (service->switcheroo_pending || service->upower_pending ||
           service->power_profile_pending || service->policy_services_pending)
        g_main_context_iteration(g_main_context_default(), TRUE);
    service_unref(service);
}
