#include "maccontrold.h"

#include <glib/gstdio.h>
#include <string.h>

struct test_fixture {
    GTestDBus *bus;
    GDBusConnection *connection;
    struct mc_platform_roots roots;
    struct mc_service *service;
    gchar *directory;
    gchar *sysfs_root;
    gchar *proc_root;
    gchar *os_release;
};

static void write_fixture_file(const gchar *root, const gchar *relative,
                               const gchar *contents)
{
    gchar *path = g_build_filename(root, relative, NULL);
    gchar *parent = g_path_get_dirname(path);
    g_assert_cmpint(g_mkdir_with_parents(parent, 0700), ==, 0);
    g_assert_true(g_file_set_contents(path, contents, -1, NULL));
    g_free(parent);
    g_free(path);
}

static void remove_fixture_file(const gchar *root, const gchar *relative)
{
    gchar *path = g_build_filename(root, relative, NULL);
    g_assert_nonnull(path);
    g_assert_cmpint(g_remove(path), ==, 0);
    g_free(path);
}

static void setup_fixture(struct test_fixture *fixture, gconstpointer data)
{
    (void)data;
    GError *error = NULL;
    fixture->bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(fixture->bus);
    fixture->connection = g_dbus_connection_new_for_address_sync(
        g_test_dbus_get_bus_address(fixture->bus),
        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
        NULL, NULL, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->connection);

    fixture->directory = g_dir_make_tmp("maccontrold-test-XXXXXX", &error);
    g_assert_no_error(error);
    fixture->sysfs_root = g_build_filename(fixture->directory, "sys", NULL);
    fixture->proc_root = g_build_filename(fixture->directory, "proc", NULL);
    fixture->os_release = g_build_filename(fixture->directory,
                                            "os-release", NULL);
    fixture->roots = (struct mc_platform_roots){
        .sysfs_root = fixture->sysfs_root,
        .proc_root = fixture->proc_root,
        .os_release_path = fixture->os_release
    };
    write_fixture_file(fixture->sysfs_root, "class/dmi/id/sys_vendor",
                       "Apple Inc.\n");
    write_fixture_file(fixture->sysfs_root, "class/dmi/id/product_name",
                       "MacBookPro11,5\n");
    write_fixture_file(fixture->sysfs_root,
                       "devices/system/cpu/present", "0-7\n");
    write_fixture_file(fixture->proc_root, "sys/kernel/osrelease",
                       "6.18.synthetic\n");
    write_fixture_file(fixture->proc_root, "meminfo",
                       "MemTotal:       16384000 kB\nMemFree: 1 kB\n");
    g_assert_true(g_file_set_contents(fixture->os_release,
        "NAME=\"Synthetic Linux\"\nID=fixture\n", -1, NULL));

    fixture->service = mc_service_register(fixture->connection,
                                            &fixture->roots, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->service);
}

static void teardown_fixture(struct test_fixture *fixture,
                             gconstpointer data)
{
    (void)data;
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    if (fixture->connection) {
        (void)g_dbus_connection_close_sync(fixture->connection, NULL, NULL);
        g_clear_object(&fixture->connection);
    }
    g_test_dbus_down(fixture->bus);
    g_clear_object(&fixture->bus);

    gchar *paths[] = {
        g_build_filename(fixture->sysfs_root, "class/dmi/id/sys_vendor", NULL),
        g_build_filename(fixture->sysfs_root, "class/dmi/id/product_name", NULL),
        g_build_filename(fixture->sysfs_root, "devices/system/cpu/present", NULL),
        g_build_filename(fixture->proc_root, "sys/kernel/osrelease", NULL),
        g_build_filename(fixture->proc_root, "meminfo", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/drm/card0/device/power/runtime_status", NULL),
        g_build_filename(fixture->sysfs_root, "class/drm/card0/device/vendor", NULL),
        g_build_filename(fixture->sysfs_root, "class/drm/card0/device/device", NULL),
        g_build_filename(fixture->sysfs_root, "class/drm/card0/device/boot_vga", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/drm/card1/device/power/runtime_status", NULL),
        g_build_filename(fixture->sysfs_root, "class/drm/card1/device/vendor", NULL),
        g_build_filename(fixture->sysfs_root, "class/drm/card1/device/device", NULL),
        g_build_filename(fixture->sysfs_root, "class/drm/card1/device/boot_vga", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/backlight/intel_backlight/brightness", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/backlight/intel_backlight/max_brightness", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/backlight/bad/brightness", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/backlight/bad/max_brightness", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/backlight/zero/brightness", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/backlight/zero/max_brightness", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/leds/smc::kbd_backlight/brightness", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/leds/smc::kbd_backlight/max_brightness", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpufreq/policy0/scaling_cur_freq", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpufreq/policy0/scaling_min_freq", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpufreq/policy0/scaling_max_freq", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpufreq/policy0/scaling_driver", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpufreq/policy0/scaling_governor", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpufreq/policy0/scaling_available_governors", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpufreq/policy0/energy_performance_preference", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpufreq/policy0/energy_performance_available_preferences", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/powercap/intel-rapl:0/name", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/powercap/intel-rapl:0/energy_uj", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/powercap/intel-rapl:0/max_energy_range_uj", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/powercap/intel-rapl:0/constraint_0_power_limit_uw", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/powercap/intel-rapl:0/constraint_0_max_power_uw", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpufreq/policy1/scaling_cur_freq", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpu0/topology/physical_package_id", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpu0/thermal_throttle/core_throttle_count", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpu0/thermal_throttle/package_throttle_count", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpu0/thermal_throttle/core_throttle_total_time_ms", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpu0/thermal_throttle/package_throttle_max_time_ms", NULL),
        g_build_filename(fixture->sysfs_root,
            "devices/system/cpu/cpu1/thermal_throttle/core_throttle_count", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/powercap/amd-rapl:0/name", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/powercap/amd-rapl:0/constraint_0_power_limit_uw", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/powercap/amd-rapl:0/constraint_0_max_power_uw", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/power_supply/BAT0/type", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/power_supply/BAT0/charge_control_start_threshold", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/power_supply/BAT0/charge_control_end_threshold", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/power_supply/BAT1/type", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/power_supply/BAT1/charge_control_start_threshold", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/power_supply/BAT1/charge_control_end_threshold", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/power_supply/AC/type", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/power_supply/AC/charge_control_end_threshold", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/power_supply/BAT2/type", NULL),
        g_build_filename(fixture->sysfs_root,
            "class/power_supply/BAT2/charge_control_end_threshold", NULL),
        g_strdup(fixture->os_release)
    };
    for (guint i = 0; i < G_N_ELEMENTS(paths); i++) {
        (void)g_unlink(paths[i]);
        gchar *parent = g_path_get_dirname(paths[i]);
        while (g_strcmp0(parent, fixture->directory) != 0 &&
               g_str_has_prefix(parent, fixture->directory)) {
            (void)g_rmdir(parent);
            gchar *next = g_path_get_dirname(parent);
            g_free(parent);
            parent = next;
        }
        g_free(parent);
        g_free(paths[i]);
    }
    (void)g_rmdir(fixture->sysfs_root);
    (void)g_rmdir(fixture->proc_root);
    (void)g_rmdir(fixture->directory);
    g_free(fixture->sysfs_root);
    g_free(fixture->proc_root);
    g_free(fixture->os_release);
    g_free(fixture->directory);
}

struct method_call_state {
    GMainLoop *loop;
    GVariant *reply;
    GError *error;
};

static void method_call_done(GObject *source, GAsyncResult *result,
                             gpointer user_data)
{
    struct method_call_state *state = user_data;
    state->reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),
                                                 result, &state->error);
    g_main_loop_quit(state->loop);
}

static GVariant *call_method(struct test_fixture *fixture, const gchar *method,
                             GVariant *parameters, GError **error)
{
    struct method_call_state state = {
        .loop = g_main_loop_new(NULL, FALSE)
    };
    g_dbus_connection_call(fixture->connection,
        g_dbus_connection_get_unique_name(fixture->connection),
        MACCONTROLD_OBJECT_PATH, MACCONTROLD_INTERFACE, method, parameters,
        NULL, G_DBUS_CALL_FLAGS_NONE, 3000, NULL, method_call_done, &state);
    g_main_loop_run(state.loop);
    g_main_loop_unref(state.loop);
    if (state.error && error) g_propagate_error(error, state.error);
    else g_clear_error(&state.error);
    return state.reply;
}

static void test_version_signature(struct test_fixture *fixture,
                                   gconstpointer data)
{
    (void)data;
    GVariant *reply = call_method(fixture, "GetVersion",
                                   g_variant_new("()"), NULL);
    g_assert_nonnull(reply);
    g_assert_true(g_variant_is_of_type(reply, G_VARIANT_TYPE("(ss)")));
    const gchar *version = NULL;
    const gchar *api_major = NULL;
    g_variant_get(reply, "(&s&s)", &version, &api_major);
    g_assert_cmpstr(version, ==, MACCONTROLD_VERSION);
    g_assert_cmpstr(api_major, ==, MACCONTROLD_API_MAJOR);
    g_variant_unref(reply);
}

static void test_platform_and_capabilities(struct test_fixture *fixture,
                                           gconstpointer data)
{
    (void)data;
    GVariant *reply = call_method(fixture, "GetPlatform",
                                   g_variant_new("()"), NULL);
    g_assert_true(g_variant_is_of_type(reply, G_VARIANT_TYPE("(a{sv})")));
    GVariant *properties = g_variant_get_child_value(reply, 0);
    const gchar *product = NULL;
    g_assert_true(g_variant_lookup(properties, "product-name", "&s", &product));
    g_assert_cmpstr(product, ==, "MacBookPro11,5");
    const gchar *kernel = NULL;
    g_assert_true(g_variant_lookup(properties, "kernel-release", "&s", &kernel));
    g_assert_cmpstr(kernel, ==, "6.18.synthetic");
    guint64 memory = 0U;
    g_assert_true(g_variant_lookup(properties, "memory-total-kib", "t", &memory));
    g_assert_cmpuint(memory, ==, 16384000U);
    const gchar *os_name = NULL;
    g_assert_true(g_variant_lookup(properties, "os-name", "&s", &os_name));
    g_assert_cmpstr(os_name, ==, "Synthetic Linux");
    const gchar *snapshot_state = NULL;
    g_assert_true(g_variant_lookup(properties, "snapshot-state", "&s",
                                    &snapshot_state));
    g_assert_cmpstr(snapshot_state, ==, "fresh");
    guint64 snapshot_age = G_MAXUINT64;
    g_assert_true(g_variant_lookup(properties, "snapshot-age-usec", "t",
                                    &snapshot_age));
    g_assert_cmpuint(snapshot_age, <, 15U * G_USEC_PER_SEC);
    g_variant_unref(properties);
    g_variant_unref(reply);

    reply = call_method(fixture, "GetCapabilities", g_variant_new("()"), NULL);
    GVariant *capabilities = g_variant_get_child_value(reply, 0);
    g_assert_true(g_variant_is_of_type(capabilities, G_VARIANT_TYPE("as")));
    gboolean found_dmi = FALSE;
    GVariantIter iter;
    const gchar *item = NULL;
    g_variant_iter_init(&iter, capabilities);
    while (g_variant_iter_next(&iter, "&s", &item))
        if (g_strcmp0(item, "platform.dmi") == 0) found_dmi = TRUE;
    g_assert_true(found_dmi);
    g_variant_unref(capabilities);
    g_variant_unref(reply);
}

static void test_stale_platform_is_explicit_on_dbus(
    struct test_fixture *fixture, gconstpointer data)
{
    (void)data;
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    const struct mc_service_options invalid = {
        .platform_snapshot_max_age_us = 0,
        .platform_refresh_interval_ms = 100U
    };
    GError *error = NULL;
    struct mc_service *service = mc_service_register_with_options(
        fixture->connection, &fixture->roots, &invalid, &error);
    g_assert_null(service);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
    g_clear_error(&error);

    const struct mc_service_options short_lifetime = {
        .platform_snapshot_max_age_us = 1,
        .platform_refresh_interval_ms = 60000U
    };
    fixture->service = mc_service_register_with_options(fixture->connection,
        &fixture->roots, &short_lifetime, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->service);
    GVariant *reply = call_method(fixture, "GetPlatform", g_variant_new("()"),
                                  &error);
    g_assert_no_error(error);
    g_assert_nonnull(reply);
    GVariant *properties = g_variant_get_child_value(reply, 0);
    const gchar *state = NULL;
    g_assert_true(g_variant_lookup(properties, "snapshot-state", "&s", &state));
    g_assert_cmpstr(state, ==, "stale");
    guint64 age = 0U;
    g_assert_true(g_variant_lookup(properties, "snapshot-age-usec", "t", &age));
    g_assert_cmpuint(age, >, 1U);
    g_assert_null(g_variant_lookup_value(properties, "product-name", NULL));
    g_variant_unref(properties);
    g_variant_unref(reply);
}

static void test_unavailable_providers_are_explicit(
    struct test_fixture *fixture, gconstpointer data)
{
    (void)data;
    GVariant *reply = call_method(fixture, "GetGraphicsDevices",
                                   g_variant_new("()"), NULL);
    g_assert_true(g_variant_is_of_type(reply,
                                       G_VARIANT_TYPE("(a(sa{sv}))")));
    GVariant *devices = g_variant_get_child_value(reply, 0);
    g_assert_cmpuint(g_variant_n_children(devices), ==, 0U);
    g_variant_unref(devices);
    g_variant_unref(reply);

    reply = call_method(fixture, "GetCapabilities", g_variant_new("()"), NULL);
    GVariant *capabilities = g_variant_get_child_value(reply, 0U);
    gboolean switcheroo_capability = FALSE;
    GVariantIter capability_iter;
    const gchar *capability = NULL;
    g_variant_iter_init(&capability_iter, capabilities);
    while (g_variant_iter_next(&capability_iter, "&s", &capability))
        if (g_strcmp0(capability, "graphics.switcheroo-launch-metadata") == 0)
            switcheroo_capability = TRUE;
    g_assert_false(switcheroo_capability);
    g_variant_unref(capabilities);
    g_variant_unref(reply);

    reply = call_method(fixture, "GetPowerStatus", g_variant_new("()"), NULL);
    GVariant *status = g_variant_get_child_value(reply, 0);
    gboolean available = TRUE;
    g_assert_true(g_variant_lookup(status, "provider-available", "b",
                                   &available));
    g_assert_false(available);
    const gchar *state = NULL;
    g_assert_true(g_variant_lookup(status, "provider-state", "&s", &state));
    g_assert_cmpstr(state, ==, "unavailable");
    g_assert_null(g_variant_lookup_value(status, "cpu-temperature", NULL));
    g_variant_unref(status);
    g_variant_unref(reply);

    reply = call_method(fixture, "GetPowerProfileStatus", g_variant_new("()"),
                        NULL);
    status = g_variant_get_child_value(reply, 0U);
    available = TRUE;
    g_assert_true(g_variant_lookup(status, "provider-available", "b",
                                   &available));
    g_assert_false(available);
    g_variant_unref(status);
    g_variant_unref(reply);

    reply = call_method(fixture, "GetCpuPowerStatus", g_variant_new("()"),
                        NULL);
    status = g_variant_get_child_value(reply, 0U);
    available = TRUE;
    g_assert_true(g_variant_lookup(status, "provider-available", "b",
                                   &available));
    g_assert_false(available);
    g_assert_true(g_variant_lookup(status, "provider-state", "&s", &state));
    g_assert_cmpstr(state, ==, "unavailable");
    g_variant_unref(status);
    g_variant_unref(reply);
}

static void test_upower_parsing(void)
{
    GVariantBuilder root;
    g_variant_builder_init(&root, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&root, "{sv}", "OnBattery",
                          g_variant_new_boolean(TRUE));
    GVariant *root_properties = g_variant_ref_sink(g_variant_builder_end(&root));
    GVariantBuilder device;
    g_variant_builder_init(&device, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&device, "{sv}", "IsPresent",
                          g_variant_new_boolean(TRUE));
    g_variant_builder_add(&device, "{sv}", "Percentage",
                          g_variant_new_double(76.5));
    g_variant_builder_add(&device, "{sv}", "State",
                          g_variant_new_uint32(2U));
    g_variant_builder_add(&device, "{sv}", "EnergyFull",
                          g_variant_new_double(70.0));
    g_variant_builder_add(&device, "{sv}", "TimeToEmpty",
                          g_variant_new_int64(7200));
    GVariant *device_properties =
        g_variant_ref_sink(g_variant_builder_end(&device));
    GError *error = NULL;
    GVariant *status = mc_upower_status(root_properties, device_properties,
                                        &error);
    g_assert_no_error(error);
    g_assert_nonnull(status);
    gboolean available = FALSE;
    gboolean on_battery = FALSE;
    gboolean present = FALSE;
    gdouble percentage = 0.0;
    const gchar *state = NULL;
    gint64 time_to_empty = 0;
    g_assert_true(g_variant_lookup(status, "provider-available", "b",
                                   &available));
    g_assert_true(available);
    g_assert_true(g_variant_lookup(status, "on-battery", "b", &on_battery));
    g_assert_true(on_battery);
    g_assert_true(g_variant_lookup(status, "battery-present", "b", &present));
    g_assert_true(present);
    g_assert_true(g_variant_lookup(status, "battery-percentage", "d",
                                   &percentage));
    g_assert_cmpfloat(percentage, ==, 76.5);
    g_assert_true(g_variant_lookup(status, "battery-state", "&s", &state));
    g_assert_cmpstr(state, ==, "discharging");
    g_assert_true(g_variant_lookup(status, "time-to-empty-sec", "x",
                                   &time_to_empty));
    g_assert_cmpint(time_to_empty, ==, 7200);
    g_variant_unref(status);
    g_variant_unref(device_properties);

    g_variant_builder_init(&device, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&device, "{sv}", "IsPresent",
                          g_variant_new_boolean(TRUE));
    g_variant_builder_add(&device, "{sv}", "Percentage",
                          g_variant_new_double(101.0));
    device_properties = g_variant_ref_sink(g_variant_builder_end(&device));
    status = mc_upower_status(root_properties, device_properties, &error);
    g_assert_no_error(error);
    g_assert_null(g_variant_lookup_value(status, "battery-percentage", NULL));
    g_variant_unref(status);
    g_variant_unref(device_properties);

    g_variant_builder_init(&device, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&device, "{sv}", "IsPresent",
                          g_variant_new_boolean(FALSE));
    g_variant_builder_add(&device, "{sv}", "Percentage",
                          g_variant_new_double(0.0));
    device_properties = g_variant_ref_sink(g_variant_builder_end(&device));
    status = mc_upower_status(root_properties, device_properties, &error);
    g_assert_no_error(error);
    g_assert_null(g_variant_lookup_value(status, "battery-percentage", NULL));
    g_variant_unref(status);
    g_variant_unref(device_properties);

    g_variant_unref(root_properties);

    status = mc_upower_status(NULL, NULL, &error);
    g_assert_null(status);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
    g_clear_error(&error);
}

static GVariant *power_profile_properties(const gchar *active)
{
    GVariantBuilder profiles;
    g_variant_builder_init(&profiles, G_VARIANT_TYPE("aa{sv}"));
    const gchar *names[] = {"power-saver", "balanced"};
    for (guint i = 0; i < G_N_ELEMENTS(names); i++) {
        GVariantBuilder profile;
        g_variant_builder_init(&profile, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&profile, "{sv}", "Profile",
                              g_variant_new_string(names[i]));
        g_variant_builder_add(&profile, "{sv}", "Driver",
                              g_variant_new_string("synthetic"));
        g_variant_builder_add(&profiles, "@a{sv}",
                              g_variant_builder_end(&profile));
    }
    GVariantBuilder properties;
    g_variant_builder_init(&properties, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&properties, "{sv}", "ActiveProfile",
                          g_variant_new_string(active));
    g_variant_builder_add(&properties, "{sv}", "Profiles",
                          g_variant_builder_end(&profiles));
    g_variant_builder_add(&properties, "{sv}", "PerformanceDegraded",
                          g_variant_new_string(""));
    return g_variant_ref_sink(g_variant_builder_end(&properties));
}

static void test_power_profile_parsing(void)
{
    GVariant *raw = power_profile_properties("balanced");
    GError *error = NULL;
    GVariant *status = mc_power_profiles_status(raw, &error);
    g_assert_no_error(error);
    g_assert_nonnull(status);
    const gchar *active = NULL;
    g_assert_true(g_variant_lookup(status, "active-profile", "&s", &active));
    g_assert_cmpstr(active, ==, "balanced");
    GVariant *profiles = g_variant_lookup_value(status, "available-profiles",
                                                 G_VARIANT_TYPE_STRING_ARRAY);
    g_assert_nonnull(profiles);
    g_assert_cmpuint(g_variant_n_children(profiles), ==, 2U);
    g_variant_unref(profiles);
    g_variant_unref(status);
    g_variant_unref(raw);

    raw = power_profile_properties("performance");
    status = mc_power_profiles_status(raw, &error);
    g_assert_null(status);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_clear_error(&error);
    g_variant_unref(raw);

    status = mc_power_profiles_status(NULL, &error);
    g_assert_null(status);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
    g_clear_error(&error);
}

static void test_cpu_power_sysfs_observations(
    struct test_fixture *fixture, gconstpointer data)
{
    (void)data;
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpufreq/policy0/scaling_cur_freq", "1800000\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpufreq/policy0/scaling_min_freq", "800000\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpufreq/policy0/scaling_max_freq", "3600000\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpufreq/policy0/scaling_driver", "intel_pstate\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpufreq/policy0/scaling_governor", "powersave\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpufreq/policy0/scaling_available_governors",
        "performance powersave\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpufreq/policy0/energy_performance_preference",
        "balance_performance\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpufreq/policy0/energy_performance_available_preferences",
        "performance balance_performance balance_power power\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpufreq/policy1/scaling_cur_freq", "not-a-number\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpu0/topology/physical_package_id", "0\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpu0/thermal_throttle/core_throttle_count",
        "17\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpu0/thermal_throttle/package_throttle_count",
        "12345678901234\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpu0/thermal_throttle/core_throttle_total_time_ms",
        "321\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpu0/thermal_throttle/package_throttle_max_time_ms",
        "88\n");
    write_fixture_file(fixture->sysfs_root,
        "devices/system/cpu/cpu1/thermal_throttle/core_throttle_count",
        "not-a-counter\n");
    write_fixture_file(fixture->sysfs_root,
        "class/powercap/intel-rapl:0/name", "package-0\n");
    write_fixture_file(fixture->sysfs_root,
        "class/powercap/intel-rapl:0/energy_uj", "1000000\n");
    write_fixture_file(fixture->sysfs_root,
        "class/powercap/intel-rapl:0/max_energy_range_uj", "262143328850\n");
    write_fixture_file(fixture->sysfs_root,
        "class/powercap/intel-rapl:0/constraint_0_power_limit_uw", "35000000\n");
    write_fixture_file(fixture->sysfs_root,
        "class/powercap/intel-rapl:0/constraint_0_max_power_uw", "55000000\n");
    write_fixture_file(fixture->sysfs_root,
        "class/powercap/amd-rapl:0/name", "malformed-package\n");
    write_fixture_file(fixture->sysfs_root,
        "class/powercap/amd-rapl:0/constraint_0_power_limit_uw", "60000000\n");
    write_fixture_file(fixture->sysfs_root,
        "class/powercap/amd-rapl:0/constraint_0_max_power_uw", "50000000\n");
    const struct mc_service_options options = {
        .platform_snapshot_max_age_us = 2 * G_USEC_PER_SEC,
        .platform_refresh_interval_ms = 100U
    };
    GError *error = NULL;
    fixture->service = mc_service_register_with_options(fixture->connection,
        &fixture->roots, &options, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->service);
    GVariant *reply = call_method(fixture, "GetCpuPowerStatus",
                                  g_variant_new("()"), &error);
    g_assert_no_error(error);
    GVariant *status = g_variant_get_child_value(reply, 0U);
    gboolean available = FALSE;
    g_assert_true(g_variant_lookup(status, "provider-available", "b",
                                   &available));
    g_assert_true(available);
    const gchar *state = NULL;
    g_assert_true(g_variant_lookup(status, "provider-state", "&s", &state));
    g_assert_cmpstr(state, ==, "fresh");
    GVariant *policies = g_variant_lookup_value(status, "cpu-policies",
                                                 G_VARIANT_TYPE("a(sa{sv})"));
    GVariant *rapl = g_variant_lookup_value(status, "rapl-packages",
                                             G_VARIANT_TYPE("a(sa{sv})"));
    GVariant *throttle = g_variant_lookup_value(status,
        "thermal-throttle-observations", G_VARIANT_TYPE("a(sa{sv})"));
    g_assert_nonnull(policies);
    g_assert_nonnull(rapl);
    g_assert_nonnull(throttle);
    g_assert_cmpuint(g_variant_n_children(policies), ==, 1U);
    g_assert_cmpuint(g_variant_n_children(rapl), ==, 1U);
    g_assert_cmpuint(g_variant_n_children(throttle), ==, 1U);
    const gchar *id = NULL;
    GVariant *properties = NULL;
    g_variant_get_child(policies, 0U, "(&s@a{sv})", &id, &properties);
    g_assert_cmpstr(id, ==, "cpu-policy:policy0");
    const gchar *governor = NULL, *preference = NULL;
    guint64 current = 0U;
    g_assert_true(g_variant_lookup(properties, "governor", "&s", &governor));
    g_assert_cmpstr(governor, ==, "powersave");
    g_assert_true(g_variant_lookup(properties, "energy-preference", "&s",
                                   &preference));
    g_assert_cmpstr(preference, ==, "balance_performance");
    g_assert_true(g_variant_lookup(properties, "driver-reported-current-khz",
                                   "t", &current));
    g_assert_cmpuint(current, ==, 1800000U);
    g_variant_unref(properties);
    g_variant_get_child(rapl, 0U, "(&s@a{sv})", &id, &properties);
    g_assert_cmpstr(id, ==, "rapl:intel-rapl:0");
    gboolean constraints = FALSE;
    g_assert_true(g_variant_lookup(properties,
        "power-limit-constraints-present", "b", &constraints));
    g_assert_true(constraints);
    g_variant_unref(properties);
    g_variant_get_child(throttle, 0U, "(&s@a{sv})", &id, &properties);
    g_assert_cmpstr(id, ==, "cpu0");
    guint64 core_count = 0U, package_count = 0U, package_id = G_MAXUINT64;
    g_assert_true(g_variant_lookup(properties, "core-throttle-count", "t",
                                   &core_count));
    g_assert_cmpuint(core_count, ==, 17U);
    g_assert_true(g_variant_lookup(properties, "package-throttle-count", "t",
                                   &package_count));
    g_assert_cmpuint(package_count, ==, G_GUINT64_CONSTANT(12345678901234));
    g_assert_true(g_variant_lookup(properties, "physical-package-id", "t",
                                   &package_id));
    g_assert_cmpuint(package_id, ==, 0U);
    g_variant_unref(properties);
    g_variant_unref(policies);
    g_variant_unref(rapl);
    g_variant_unref(throttle);
    g_variant_unref(status);
    g_variant_unref(reply);

    reply = call_method(fixture, "GetCapabilities", g_variant_new("()"),
                        &error);
    g_assert_no_error(error);
    GVariant *caps = g_variant_get_child_value(reply, 0U);
    gboolean has_frequency = FALSE, has_epp = FALSE, has_rapl = FALSE;
    gboolean has_throttle = FALSE;
    GVariantIter iter;
    const gchar *capability = NULL;
    g_variant_iter_init(&iter, caps);
    while (g_variant_iter_next(&iter, "&s", &capability)) {
        if (g_strcmp0(capability, "cpu.frequency-policy-read") == 0)
            has_frequency = TRUE;
        if (g_strcmp0(capability, "cpu.energy-preference-read") == 0)
            has_epp = TRUE;
        if (g_strcmp0(capability, "cpu.rapl-read") == 0)
            has_rapl = TRUE;
        if (g_strcmp0(capability, "cpu.thermal-throttle-read") == 0)
            has_throttle = TRUE;
    }
    g_assert_true(has_frequency);
    g_assert_true(has_epp);
    g_assert_true(has_rapl);
    g_assert_true(has_throttle);
    g_variant_unref(caps);
    g_variant_unref(reply);

    const gchar *non_throttle_files[] = {
        "devices/system/cpu/cpufreq/policy0/scaling_cur_freq",
        "devices/system/cpu/cpufreq/policy0/scaling_min_freq",
        "devices/system/cpu/cpufreq/policy0/scaling_max_freq",
        "devices/system/cpu/cpufreq/policy0/scaling_driver",
        "devices/system/cpu/cpufreq/policy0/scaling_governor",
        "devices/system/cpu/cpufreq/policy0/scaling_available_governors",
        "devices/system/cpu/cpufreq/policy0/energy_performance_preference",
        "devices/system/cpu/cpufreq/policy0/energy_performance_available_preferences",
        "devices/system/cpu/cpufreq/policy1/scaling_cur_freq",
        "class/powercap/intel-rapl:0/name",
        "class/powercap/intel-rapl:0/energy_uj",
        "class/powercap/intel-rapl:0/max_energy_range_uj",
        "class/powercap/intel-rapl:0/constraint_0_power_limit_uw",
        "class/powercap/intel-rapl:0/constraint_0_max_power_uw"
    };
    for (gsize i = 0U; i < G_N_ELEMENTS(non_throttle_files); i++)
        remove_fixture_file(fixture->sysfs_root, non_throttle_files[i]);
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    fixture->service = mc_service_register(fixture->connection,
        &fixture->roots, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->service);
    reply = call_method(fixture, "GetCpuPowerStatus", g_variant_new("()"),
                        &error);
    g_assert_no_error(error);
    status = g_variant_get_child_value(reply, 0U);
    available = FALSE;
    g_assert_true(g_variant_lookup(status, "provider-available", "b",
                                   &available));
    g_assert_true(available);
    throttle = g_variant_lookup_value(status,
        "thermal-throttle-observations", G_VARIANT_TYPE("a(sa{sv})"));
    g_assert_nonnull(throttle);
    g_assert_cmpuint(g_variant_n_children(throttle), ==, 1U);
    g_variant_unref(throttle);
    g_variant_unref(status);
    g_variant_unref(reply);
}

static void test_battery_charge_threshold_readback(
    struct test_fixture *fixture, gconstpointer data)
{
    (void)data;
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    write_fixture_file(fixture->sysfs_root,
        "class/power_supply/BAT0/type", "Battery\n");
    write_fixture_file(fixture->sysfs_root,
        "class/power_supply/BAT0/charge_control_start_threshold", "50\n");
    write_fixture_file(fixture->sysfs_root,
        "class/power_supply/BAT0/charge_control_end_threshold", "80\n");
    write_fixture_file(fixture->sysfs_root,
        "class/power_supply/BAT1/type", "Battery\n");
    write_fixture_file(fixture->sysfs_root,
        "class/power_supply/BAT1/charge_control_start_threshold", "90\n");
    write_fixture_file(fixture->sysfs_root,
        "class/power_supply/BAT1/charge_control_end_threshold", "80\n");
    write_fixture_file(fixture->sysfs_root,
        "class/power_supply/AC/type", "Mains\n");
    write_fixture_file(fixture->sysfs_root,
        "class/power_supply/AC/charge_control_end_threshold", "100\n");
    write_fixture_file(fixture->sysfs_root,
        "class/power_supply/BAT2/type", "Battery\n");
    write_fixture_file(fixture->sysfs_root,
        "class/power_supply/BAT2/charge_control_end_threshold", "101\n");
    const struct mc_service_options options = {
        .platform_snapshot_max_age_us = 2 * G_USEC_PER_SEC,
        .platform_refresh_interval_ms = 100U
    };
    GError *error = NULL;
    fixture->service = mc_service_register_with_options(fixture->connection,
        &fixture->roots, &options, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->service);

    GVariant *reply = call_method(fixture, "GetPowerStatus",
                                  g_variant_new("()"), &error);
    g_assert_no_error(error);
    GVariant *status = g_variant_get_child_value(reply, 0U);
    const gchar *provider_state = NULL, *threshold_state = NULL;
    gboolean upower_available = TRUE;
    g_assert_true(g_variant_lookup(status, "provider-available", "b",
                                   &upower_available));
    g_assert_false(upower_available);
    g_assert_true(g_variant_lookup(status, "provider-state", "&s",
                                   &provider_state));
    g_assert_cmpstr(provider_state, ==, "unavailable");
    g_assert_true(g_variant_lookup(status, "charge-threshold-provider-state",
                                   "&s", &threshold_state));
    g_assert_cmpstr(threshold_state, ==, "fresh");
    GVariant *thresholds = g_variant_lookup_value(status, "charge-thresholds",
                                                   G_VARIANT_TYPE("a(sa{sv})"));
    g_assert_nonnull(thresholds);
    g_assert_cmpuint(g_variant_n_children(thresholds), ==, 1U);
    const gchar *name = NULL;
    GVariant *properties = NULL;
    g_variant_get_child(thresholds, 0U, "(&s@a{sv})", &name, &properties);
    g_assert_cmpstr(name, ==, "BAT0");
    guint64 start = 0U, end = 0U;
    g_assert_true(g_variant_lookup(properties,
        "charge-start-threshold-percent", "t", &start));
    g_assert_true(g_variant_lookup(properties,
        "charge-end-threshold-percent", "t", &end));
    g_assert_cmpuint(start, ==, 50U);
    g_assert_cmpuint(end, ==, 80U);
    g_variant_unref(properties);
    g_variant_unref(thresholds);
    g_variant_unref(status);
    g_variant_unref(reply);

    reply = call_method(fixture, "GetCapabilities", g_variant_new("()"),
                        &error);
    g_assert_no_error(error);
    GVariant *caps = g_variant_get_child_value(reply, 0U);
    gboolean threshold_capability = FALSE;
    GVariantIter iter;
    const gchar *capability = NULL;
    g_variant_iter_init(&iter, caps);
    while (g_variant_iter_next(&iter, "&s", &capability))
        if (g_strcmp0(capability, "battery.charge-threshold-read") == 0)
            threshold_capability = TRUE;
    g_assert_true(threshold_capability);
    g_variant_unref(caps);
    g_variant_unref(reply);
}

static void test_policy_service_diagnostics(void)
{
    GVariantBuilder units;
    g_variant_builder_init(&units, G_VARIANT_TYPE("a(ssssssouso)"));
    g_variant_builder_add(&units, "(ssssssouso)", "tlp.service",
        "TLP system service", "loaded", "active", "running", "",
        "/org/freedesktop/systemd1/unit/tlp_2eservice", 0U, "", "/");
    g_variant_builder_add(&units, "(ssssssouso)", "cups.service",
        "CUPS Scheduler", "loaded", "active", "running", "",
        "/org/freedesktop/systemd1/unit/cups_2eservice", 0U, "", "/");
    g_variant_builder_add(&units, "(ssssssouso)",
        "power-profiles-daemon.service", "Power Profiles Daemon", "loaded",
        "inactive", "dead", "", "/org/freedesktop/systemd1/unit/ppd_2eservice",
        0U, "", "/");
    GVariant *input = g_variant_ref_sink(g_variant_builder_end(&units));
    GError *error = NULL;
    GVariant *status = mc_policy_services_status(input, &error);
    g_assert_no_error(error);
    g_assert_nonnull(status);
    const gchar *coverage = NULL, *attribution = NULL;
    g_assert_true(g_variant_lookup(status, "coverage", "&s", &coverage));
    g_assert_cmpstr(coverage, ==, "known-systemd-units-only");
    g_assert_true(g_variant_lookup(status, "owner-attribution", "&s",
                                   &attribution));
    g_assert_cmpstr(attribution, ==, "not-provided-by-systemd");
    GVariant *observed = g_variant_lookup_value(status,
        "observed-policy-services", G_VARIANT_TYPE("a(sa{sv})"));
    g_assert_nonnull(observed);
    g_assert_cmpuint(g_variant_n_children(observed), ==, 2U);
    GVariant *possible = g_variant_lookup_value(status,
        "possible-policy-conflicts", G_VARIANT_TYPE("as"));
    g_assert_nonnull(possible);
    g_assert_cmpuint(g_variant_n_children(possible), ==, 1U);
    const gchar *unit_name = NULL;
    g_variant_get_child(possible, 0U, "&s", &unit_name);
    g_assert_cmpstr(unit_name, ==, "tlp.service");
    g_variant_unref(possible);
    g_variant_unref(observed);
    g_variant_unref(status);
    g_variant_unref(input);

    GVariant *malformed = g_variant_ref_sink(g_variant_new_strv(NULL, 0));
    status = mc_policy_services_status(malformed, &error);
    g_assert_null(status);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
    g_clear_error(&error);
    g_variant_unref(malformed);
}

static void test_policy_status_provider_unavailable(
    struct test_fixture *fixture, gconstpointer data)
{
    (void)data;
    GError *error = NULL;
    GVariant *reply = call_method(fixture, "GetPolicyOwnershipStatus",
                                  g_variant_new("()"), &error);
    g_assert_no_error(error);
    GVariant *status = g_variant_get_child_value(reply, 0U);
    gboolean available = TRUE;
    const gchar *state = NULL, *coverage = NULL;
    g_assert_true(g_variant_lookup(status, "provider-available", "b",
                                   &available));
    g_assert_false(available);
    g_assert_true(g_variant_lookup(status, "provider-state", "&s", &state));
    g_assert_cmpstr(state, ==, "unavailable");
    g_assert_true(g_variant_lookup(status, "coverage", "&s", &coverage));
    g_assert_cmpstr(coverage, ==, "known-systemd-units-only");
    g_variant_unref(status);
    g_variant_unref(reply);
}

static const gchar fake_systemd_xml[] =
    "<node><interface name='org.freedesktop.systemd1.Manager'>"
    "<method name='ListUnits'><arg type='a(ssssssouso)' direction='out'/>"
    "</method></interface></node>";

static GDBusMethodInvocation *delayed_systemd_invocation;
static gboolean delayed_systemd_reply_done;

static gboolean return_delayed_systemd_reply(gpointer user_data)
{
    (void)user_data;
    GVariantBuilder units;
    g_variant_builder_init(&units, G_VARIANT_TYPE("a(ssssssouso)"));
    g_dbus_method_invocation_return_value(delayed_systemd_invocation,
        g_variant_new("(@a(ssssssouso))", g_variant_builder_end(&units)));
    g_clear_object(&delayed_systemd_invocation);
    delayed_systemd_reply_done = TRUE;
    return G_SOURCE_REMOVE;
}

static void fake_systemd_method_call(GDBusConnection *connection,
    const gchar *sender, const gchar *object_path, const gchar *interface_name,
    const gchar *method_name, GVariant *parameters,
    GDBusMethodInvocation *invocation, gpointer user_data)
{
    (void)connection;
    (void)sender;
    (void)object_path;
    (void)interface_name;
    (void)parameters;
    (void)user_data;
    if (g_strcmp0(method_name, "ListUnits") != 0) {
        g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR,
            G_DBUS_ERROR_UNKNOWN_METHOD, "Unsupported fake method");
        return;
    }
    if (g_getenv("MC_DELAY_SYSTEMD_LISTUNITS")) {
        g_assert_null(delayed_systemd_invocation);
        delayed_systemd_invocation = g_object_ref(invocation);
        delayed_systemd_reply_done = FALSE;
        g_timeout_add(300U, return_delayed_systemd_reply, NULL);
        return;
    }
    GVariantBuilder units;
    g_variant_builder_init(&units, G_VARIANT_TYPE("a(ssssssouso)"));
    g_variant_builder_add(&units, "(ssssssouso)", "tuned.service",
        "TuneD service", "loaded", "active", "running", "",
        "/org/freedesktop/systemd1/unit/tuned_2eservice", 0U, "", "/");
    g_dbus_method_invocation_return_value(invocation,
        g_variant_new("(@a(ssssssouso))", g_variant_builder_end(&units)));
}

static void test_unregister_cancels_pending_policy_query(
    struct test_fixture *fixture, gconstpointer data)
{
    (void)data;
    if (g_getenv("MC_SKIP_PROVIDER_DBUS")) {
        g_test_skip("Provider D-Bus message decoding has a host GLib/GIO sanitizer allocation");
        return;
    }
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    GError *error = NULL;
    GDBusNodeInfo *node = g_dbus_node_info_new_for_xml(fake_systemd_xml, &error);
    g_assert_no_error(error);
    const GDBusInterfaceVTable vtable = {
        .method_call = fake_systemd_method_call
    };
    guint registration = g_dbus_connection_register_object(fixture->connection,
        "/org/freedesktop/systemd1", node->interfaces[0], &vtable, NULL,
        NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpuint(registration, >, 0U);
    GVariant *name_reply = g_dbus_connection_call_sync(fixture->connection,
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "RequestName",
        g_variant_new("(su)", "org.freedesktop.systemd1", 0U),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    g_assert_no_error(error);
    guint32 name_result = 0U;
    g_variant_get(name_reply, "(u)", &name_result);
    g_assert_cmpuint(name_result, ==, 1U);
    g_variant_unref(name_reply);

    g_setenv("MC_DELAY_SYSTEMD_LISTUNITS", "1", TRUE);
    delayed_systemd_invocation = NULL;
    delayed_systemd_reply_done = FALSE;
    const struct mc_service_options options = {
        .platform_snapshot_max_age_us = 15 * G_USEC_PER_SEC,
        .platform_refresh_interval_ms = 60U * 1000U
    };
    fixture->service = mc_service_register_with_options(fixture->connection,
        &fixture->roots, &options, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->service);
    gint64 deadline = g_get_monotonic_time() + G_USEC_PER_SEC;
    while (!delayed_systemd_invocation && g_get_monotonic_time() < deadline) {
        while (g_main_context_iteration(NULL, FALSE)) { }
        g_usleep(1000U);
    }
    g_assert_nonnull(delayed_systemd_invocation);

    gint64 start = g_get_monotonic_time();
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    gint64 elapsed = g_get_monotonic_time() - start;
    g_assert_cmpint(elapsed, <, 250 * 1000);
    g_assert_false(delayed_systemd_reply_done);

    deadline = g_get_monotonic_time() + G_USEC_PER_SEC;
    while (!delayed_systemd_reply_done && g_get_monotonic_time() < deadline) {
        while (g_main_context_iteration(NULL, FALSE)) { }
        g_usleep(1000U);
    }
    g_assert_true(delayed_systemd_reply_done);
    g_unsetenv("MC_DELAY_SYSTEMD_LISTUNITS");
    (void)g_dbus_connection_call_sync(fixture->connection,
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "ReleaseName",
        g_variant_new("(s)", "org.freedesktop.systemd1"),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    g_assert_no_error(error);
    g_dbus_connection_unregister_object(fixture->connection, registration);
    g_dbus_node_info_unref(node);
}

static void test_policy_status_active_manager(
    struct test_fixture *fixture, gconstpointer data)
{
    (void)data;
    if (g_getenv("MC_SKIP_PROVIDER_DBUS")) {
        g_test_skip("Private systemd-manager D-Bus call triggers this host GLib/GIO worker-thread LeakSanitizer allocation; the bounded parser remains sanitizer-tested");
        return;
    }
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    GError *error = NULL;
    GDBusNodeInfo *node = g_dbus_node_info_new_for_xml(fake_systemd_xml, &error);
    g_assert_no_error(error);
    const GDBusInterfaceVTable vtable = {
        .method_call = fake_systemd_method_call
    };
    guint registration = g_dbus_connection_register_object(fixture->connection,
        "/org/freedesktop/systemd1", node->interfaces[0], &vtable, NULL,
        NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpuint(registration, >, 0U);
    GVariant *name_reply = g_dbus_connection_call_sync(fixture->connection,
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "RequestName",
        g_variant_new("(su)", "org.freedesktop.systemd1", 0U),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    g_assert_no_error(error);
    guint32 name_result = 0U;
    g_variant_get(name_reply, "(u)", &name_result);
    g_assert_cmpuint(name_result, ==, 1U);
    g_variant_unref(name_reply);
    fixture->service = mc_service_register(fixture->connection,
                                            &fixture->roots, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->service);

    gboolean observed_active = FALSE;
    for (guint attempt = 0U; attempt < 100U && !observed_active; attempt++) {
        while (g_main_context_iteration(NULL, FALSE)) { }
        GVariant *reply = call_method(fixture, "GetPolicyOwnershipStatus",
                                      g_variant_new("()"), &error);
        g_assert_no_error(error);
        GVariant *status = g_variant_get_child_value(reply, 0U);
        const gchar *state = NULL;
        if (g_variant_lookup(status, "provider-state", "&s", &state) &&
            g_strcmp0(state, "fresh") == 0) {
            GVariant *possible = g_variant_lookup_value(status,
                "possible-policy-conflicts", G_VARIANT_TYPE("as"));
            g_assert_nonnull(possible);
            if (g_variant_n_children(possible) == 1U) {
                const gchar *unit_name = NULL;
                g_variant_get_child(possible, 0U, "&s", &unit_name);
                observed_active = g_strcmp0(unit_name, "tuned.service") == 0;
            }
            g_clear_pointer(&possible, g_variant_unref);
        }
        g_variant_unref(status);
        g_variant_unref(reply);
        if (!observed_active) g_usleep(10 * 1000);
    }
    g_assert_true(observed_active);
    GVariant *capability_reply = call_method(fixture, "GetCapabilities",
        g_variant_new("()"), &error);
    g_assert_no_error(error);
    GVariant *capabilities = g_variant_get_child_value(capability_reply, 0U);
    gboolean has_policy_diagnostics = FALSE;
    GVariantIter capability_iter;
    const gchar *capability = NULL;
    g_variant_iter_init(&capability_iter, capabilities);
    while (g_variant_iter_next(&capability_iter, "&s", &capability))
        if (g_strcmp0(capability, "power.policy-service-diagnostics") == 0)
            has_policy_diagnostics = TRUE;
    g_assert_true(has_policy_diagnostics);
    g_variant_unref(capabilities);
    g_variant_unref(capability_reply);
    (void)g_dbus_connection_call_sync(fixture->connection,
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "ReleaseName",
        g_variant_new("(s)", "org.freedesktop.systemd1"),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    g_assert_no_error(error);
    g_dbus_connection_unregister_object(fixture->connection, registration);
    g_dbus_node_info_unref(node);
}

static void test_graphics_runtime_safety(struct test_fixture *fixture,
                                         gconstpointer data)
{
    (void)data;
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    write_fixture_file(fixture->sysfs_root,
        "class/drm/card0/device/power/runtime_status", "suspended\n");
    write_fixture_file(fixture->sysfs_root,
        "class/drm/card0/device/vendor", "malformed-on-purpose\n");
    write_fixture_file(fixture->sysfs_root,
        "class/drm/card0/device/device", "also-malformed\n");
    write_fixture_file(fixture->sysfs_root,
        "class/drm/card0/device/boot_vga", "1\n");
    write_fixture_file(fixture->sysfs_root,
        "class/drm/card1/device/power/runtime_status", "active\n");
    write_fixture_file(fixture->sysfs_root,
        "class/drm/card1/device/vendor", "0x8086\n");
    write_fixture_file(fixture->sysfs_root,
        "class/drm/card1/device/device", "0x1234\n");
    write_fixture_file(fixture->sysfs_root,
        "class/drm/card1/device/boot_vga", "1\n");

    GError *error = NULL;
    fixture->service = mc_service_register(fixture->connection,
        &fixture->roots, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->service);
    GVariant *reply = call_method(fixture, "GetGraphicsDevices",
                                  g_variant_new("()"), &error);
    g_assert_no_error(error);
    g_assert_nonnull(reply);
    GVariant *devices = g_variant_get_child_value(reply, 0);
    g_assert_cmpuint(g_variant_n_children(devices), ==, 2U);
    gboolean saw_suspended = FALSE;
    gboolean saw_active = FALSE;
    GVariantIter iter;
    const gchar *id = NULL;
    GVariant *properties = NULL;
    g_variant_iter_init(&iter, devices);
    while (g_variant_iter_next(&iter, "(&s@a{sv})", &id, &properties)) {
        const gchar *runtime = NULL;
        const gchar *identity_state = NULL;
        const gchar *snapshot_state = NULL;
        guint64 age = G_MAXUINT64;
        g_assert_true(g_variant_lookup(properties, "runtime-state", "&s",
                                       &runtime));
        g_assert_true(g_variant_lookup(properties, "gpu-identity-state", "&s",
                                       &identity_state));
        g_assert_true(g_variant_lookup(properties, "snapshot-state", "&s",
                                       &snapshot_state));
        g_assert_true(g_variant_lookup(properties, "snapshot-age-usec", "t",
                                       &age));
        g_assert_cmpstr(snapshot_state, ==, "fresh");
        g_assert_cmpuint(age, <, 15U * G_USEC_PER_SEC);
        if (g_strcmp0(id, "drm:card0") == 0) {
            saw_suspended = TRUE;
            g_assert_cmpstr(runtime, ==, "suspended");
            g_assert_cmpstr(identity_state, ==, "not-read-while-suspended");
            g_assert_null(g_variant_lookup_value(properties, "pci-vendor-id", NULL));
            g_assert_null(g_variant_lookup_value(properties, "pci-device-id", NULL));
        } else if (g_strcmp0(id, "drm:card1") == 0) {
            saw_active = TRUE;
            g_assert_cmpstr(runtime, ==, "active");
            g_assert_cmpstr(identity_state, ==, "available");
            guint16 vendor = 0U, device = 0U;
            gboolean boot_vga = FALSE;
            g_assert_true(g_variant_lookup(properties, "pci-vendor-id", "q",
                                           &vendor));
            g_assert_true(g_variant_lookup(properties, "pci-device-id", "q",
                                           &device));
            g_assert_cmpuint(vendor, ==, 0x8086U);
            g_assert_cmpuint(device, ==, 0x1234U);
            g_assert_true(g_variant_lookup(properties, "boot-vga", "b",
                                           &boot_vga));
            g_assert_true(boot_vga);
        }
        g_variant_unref(properties);
    }
    g_assert_true(saw_suspended);
    g_assert_true(saw_active);
    g_variant_unref(devices);
    g_variant_unref(reply);

    reply = call_method(fixture, "GetCapabilities", g_variant_new("()"),
                        &error);
    g_assert_no_error(error);
    GVariant *capabilities = g_variant_get_child_value(reply, 0);
    gboolean graphics_capability = FALSE;
    g_variant_iter_init(&iter, capabilities);
    while (g_variant_iter_next(&iter, "&s", &id))
        if (g_strcmp0(id, "graphics.drm-enumeration") == 0)
            graphics_capability = TRUE;
    g_assert_true(graphics_capability);
    g_variant_unref(capabilities);
    g_variant_unref(reply);
}

static void test_display_backlight_observations(
    struct test_fixture *fixture, gconstpointer data)
{
    (void)data;
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    write_fixture_file(fixture->sysfs_root,
        "class/backlight/intel_backlight/brightness", "50\n");
    write_fixture_file(fixture->sysfs_root,
        "class/backlight/intel_backlight/max_brightness", "100\n");
    write_fixture_file(fixture->sysfs_root,
        "class/backlight/bad/brightness", "101\n");
    write_fixture_file(fixture->sysfs_root,
        "class/backlight/bad/max_brightness", "100\n");
    write_fixture_file(fixture->sysfs_root,
        "class/backlight/zero/brightness", "0\n");
    write_fixture_file(fixture->sysfs_root,
        "class/backlight/zero/max_brightness", "0\n");
    write_fixture_file(fixture->sysfs_root,
        "class/leds/smc::kbd_backlight/brightness", "2\n");
    write_fixture_file(fixture->sysfs_root,
        "class/leds/smc::kbd_backlight/max_brightness", "8\n");
    const struct mc_service_options options = {
        .platform_snapshot_max_age_us = 2 * G_USEC_PER_SEC,
        .platform_refresh_interval_ms = 100U
    };
    GError *error = NULL;
    fixture->service = mc_service_register_with_options(fixture->connection,
        &fixture->roots, &options, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->service);

    GVariant *reply = call_method(fixture, "GetDisplayStatus",
                                  g_variant_new("()"), &error);
    g_assert_no_error(error);
    GVariant *status = g_variant_get_child_value(reply, 0U);
    const gchar *snapshot_state = NULL;
    g_assert_true(g_variant_lookup(status, "snapshot-state", "&s",
                                   &snapshot_state));
    g_assert_cmpstr(snapshot_state, ==, "fresh");
    GVariant *backlights = g_variant_lookup_value(status, "backlights",
                                                   G_VARIANT_TYPE("a(sa{sv})"));
    GVariant *keyboards = g_variant_lookup_value(status, "keyboard-backlights",
                                                  G_VARIANT_TYPE("a(sa{sv})"));
    g_assert_nonnull(backlights);
    g_assert_nonnull(keyboards);
    g_assert_cmpuint(g_variant_n_children(backlights), ==, 1U);
    g_assert_cmpuint(g_variant_n_children(keyboards), ==, 1U);
    const gchar *id = NULL;
    GVariant *properties = NULL;
    g_variant_get_child(backlights, 0U, "(&s@a{sv})", &id, &properties);
    g_assert_cmpstr(id, ==, "backlight:intel_backlight");
    guint64 current = 0U, maximum = 0U;
    gdouble percentage = 0.0;
    g_assert_true(g_variant_lookup(properties, "current", "t", &current));
    g_assert_true(g_variant_lookup(properties, "maximum", "t", &maximum));
    g_assert_true(g_variant_lookup(properties, "percentage", "d",
                                   &percentage));
    g_assert_cmpuint(current, ==, 50U);
    g_assert_cmpuint(maximum, ==, 100U);
    g_assert_cmpfloat(percentage, ==, 50.0);
    g_variant_unref(properties);
    g_variant_get_child(keyboards, 0U, "(&s@a{sv})", &id, &properties);
    g_assert_cmpstr(id, ==, "keyboard-backlight:smc::kbd_backlight");
    g_variant_unref(properties);
    g_variant_unref(backlights);
    g_variant_unref(keyboards);
    g_variant_unref(status);
    g_variant_unref(reply);

    reply = call_method(fixture, "GetCapabilities", g_variant_new("()"),
                        &error);
    g_assert_no_error(error);
    GVariant *capabilities = g_variant_get_child_value(reply, 0U);
    gboolean has_backlight = FALSE, has_keyboard = FALSE;
    GVariantIter iter;
    const gchar *capability = NULL;
    g_variant_iter_init(&iter, capabilities);
    while (g_variant_iter_next(&iter, "&s", &capability)) {
        if (g_strcmp0(capability, "display.backlight-read") == 0)
            has_backlight = TRUE;
        if (g_strcmp0(capability, "display.keyboard-backlight-read") == 0)
            has_keyboard = TRUE;
    }
    g_assert_true(has_backlight);
    g_assert_true(has_keyboard);
    g_variant_unref(capabilities);
    g_variant_unref(reply);
}

static void test_malformed_and_unsupported_calls(
    struct test_fixture *fixture, gconstpointer data)
{
    (void)data;
    GError *error = NULL;
    GVariant *reply = call_method(fixture, "GetVersion",
                                  g_variant_new("(s)", "bad"), &error);
    g_assert_null(reply);
    g_assert_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS);
    g_clear_error(&error);
    reply = call_method(fixture, "SetGraphicsPolicy",
                        g_variant_new("(s)", "hybrid"), &error);
    g_assert_null(reply);
    g_assert_error(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD);
    g_clear_error(&error);
}

static GVariant *switcheroo_properties(guint32 declared_count,
                                      const gchar *const *environment,
                                      gsize environment_count)
{
    GVariantBuilder environment_builder;
    g_variant_builder_init(&environment_builder, G_VARIANT_TYPE("as"));
    for (gsize i = 0; i < environment_count; i++)
        g_variant_builder_add(&environment_builder, "s", environment[i]);

    GVariantBuilder gpu;
    g_variant_builder_init(&gpu, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&gpu, "{sv}", "Name",
                          g_variant_new_string("Synthetic Discrete GPU"));
    g_variant_builder_add(&gpu, "{sv}", "Environment",
                          g_variant_builder_end(&environment_builder));
    g_variant_builder_add(&gpu, "{sv}", "Default",
                          g_variant_new_boolean(FALSE));
    GVariantBuilder gpus;
    g_variant_builder_init(&gpus, G_VARIANT_TYPE("a(a{sv})"));
    g_variant_builder_add(&gpus, "(@a{sv})", g_variant_builder_end(&gpu));

    GVariantBuilder properties;
    g_variant_builder_init(&properties, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&properties, "{sv}", "NumGPUs",
                          g_variant_new_uint32(declared_count));
    g_variant_builder_add(&properties, "{sv}", "GPUs",
                          g_variant_builder_end(&gpus));
    return g_variant_ref_sink(g_variant_builder_end(&properties));
}

static const gchar switcheroo_mock_xml[] =
    "<node><interface name='net.hadess.SwitcherooControl'>"
    "<property name='NumGPUs' type='u' access='read'/>"
    "<property name='GPUs' type='a(a{sv})' access='read'/>"
    "</interface></node>";

static GVariant *switcheroo_mock_get_property(GDBusConnection *connection,
    const gchar *sender, const gchar *object_path, const gchar *interface_name,
    const gchar *property_name, GError **error, gpointer user_data)
{
    (void)connection;
    (void)sender;
    (void)object_path;
    (void)interface_name;
    (void)error;
    (void)user_data;
    if (g_strcmp0(property_name, "NumGPUs") == 0)
        return g_variant_ref_sink(g_variant_new_uint32(1U));
    if (g_strcmp0(property_name, "GPUs") == 0) {
        GVariantBuilder environment;
        g_variant_builder_init(&environment, G_VARIANT_TYPE("as"));
        g_variant_builder_add(&environment, "s", "DRI_PRIME");
        g_variant_builder_add(&environment, "s", "pci-0000_01_00_0");
        GVariantBuilder gpu;
        g_variant_builder_init(&gpu, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&gpu, "{sv}", "Name",
                              g_variant_new_string("Synthetic GPU"));
        g_variant_builder_add(&gpu, "{sv}", "Environment",
                              g_variant_builder_end(&environment));
        g_variant_builder_add(&gpu, "{sv}", "Default",
                              g_variant_new_boolean(FALSE));
        GVariantBuilder gpus;
        g_variant_builder_init(&gpus, G_VARIANT_TYPE("a(a{sv})"));
        g_variant_builder_add(&gpus, "(@a{sv})",
                              g_variant_builder_end(&gpu));
        return g_variant_ref_sink(g_variant_builder_end(&gpus));
    }
    return NULL;
}

static void start_switcheroo_mock(GDBusConnection *connection,
                                 guint *registration_id,
                                 GDBusNodeInfo **node_info)
{
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_sync(connection,
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "RequestName",
        g_variant_new("(su)", "net.hadess.SwitcherooControl", 0U),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    g_assert_no_error(error);
    guint32 request_result = 0U;
    g_variant_get(reply, "(u)", &request_result);
    g_assert_cmpuint(request_result, ==, 1U);
    g_variant_unref(reply);

    *node_info = g_dbus_node_info_new_for_xml(switcheroo_mock_xml, &error);
    g_assert_no_error(error);
    static const GDBusInterfaceVTable vtable = {
        .get_property = switcheroo_mock_get_property
    };
    *registration_id = g_dbus_connection_register_object(connection,
        "/net/hadess/SwitcherooControl", (*node_info)->interfaces[0],
        &vtable, NULL, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpuint(*registration_id, !=, 0U);
}

static void stop_switcheroo_mock(GDBusConnection *connection,
                                 guint registration_id,
                                 GDBusNodeInfo *node_info)
{
    g_dbus_connection_unregister_object(connection, registration_id);
    (void)g_dbus_connection_call_sync(connection, "org.freedesktop.DBus",
        "/org/freedesktop/DBus", "org.freedesktop.DBus", "ReleaseName",
        g_variant_new("(s)", "net.hadess.SwitcherooControl"),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL);
    g_dbus_node_info_unref(node_info);
}

static gboolean graphics_reply_has_switcheroo(GVariant *reply)
{
    GVariant *devices = g_variant_get_child_value(reply, 0U);
    gboolean found = FALSE;
    GVariantIter iter;
    const gchar *id = NULL;
    GVariant *properties = NULL;
    g_variant_iter_init(&iter, devices);
    while (g_variant_iter_next(&iter, "(&s@a{sv})", &id, &properties)) {
        if (g_str_has_prefix(id, "switcheroo:")) {
            const gchar *name = NULL;
            const gchar *state = NULL;
            g_assert_true(g_variant_lookup(properties, "gpu-name", "&s", &name));
            g_assert_cmpstr(name, ==, "Synthetic GPU");
            g_assert_true(g_variant_lookup(properties, "snapshot-state", "&s",
                                            &state));
            GVariant *environment = g_variant_lookup_value(properties,
                "launch-environment", G_VARIANT_TYPE("a(ss)"));
            g_assert_nonnull(environment);
            const gchar *key = NULL, *value = NULL;
            g_variant_get_child(environment, 0U, "(&s&s)", &key, &value);
            g_assert_cmpstr(key, ==, "DRI_PRIME");
            g_assert_cmpstr(value, ==, "pci-0000_01_00_0");
            g_variant_unref(environment);
            found = g_strcmp0(state, "fresh") == 0;
        }
        g_variant_unref(properties);
    }
    g_variant_unref(devices);
    return found;
}

static gboolean graphics_reply_has_stale_switcheroo(GVariant *reply)
{
    GVariant *devices = g_variant_get_child_value(reply, 0U);
    gboolean found_stale = FALSE;
    GVariantIter iter;
    const gchar *id = NULL;
    GVariant *properties = NULL;
    g_variant_iter_init(&iter, devices);
    while (g_variant_iter_next(&iter, "(&s@a{sv})", &id, &properties)) {
        if (g_str_has_prefix(id, "switcheroo:")) {
            const gchar *state = NULL;
            guint64 age = 0U;
            g_assert_true(g_variant_lookup(properties, "snapshot-state", "&s",
                                            &state));
            g_assert_true(g_variant_lookup(properties, "snapshot-age-usec", "t",
                                            &age));
            found_stale = g_strcmp0(state, "stale") == 0 &&
                          age > 2U * G_USEC_PER_SEC;
        }
        g_variant_unref(properties);
    }
    g_variant_unref(devices);
    return found_stale;
}

static void test_switcheroo_dbus_provider(struct test_fixture *fixture,
                                          gconstpointer data)
{
    (void)data;
    if (g_getenv("MC_SKIP_PROVIDER_DBUS")) {
        g_test_skip("Private GDBus Properties.GetAll triggers a 140-byte GLib/GIO worker-thread LeakSanitizer report in this host runtime; the provider parser remains sanitizer-tested");
        return;
    }
    GVariant *initial = call_method(fixture, "GetVersion",
                                   g_variant_new("()"), NULL);
    g_assert_nonnull(initial);
    g_variant_unref(initial);
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    guint provider_registration = 0U;
    GDBusNodeInfo *provider_node = NULL;
    start_switcheroo_mock(fixture->connection, &provider_registration,
                          &provider_node);

    const struct mc_service_options options = {
        .platform_snapshot_max_age_us = 2 * G_USEC_PER_SEC,
        .platform_refresh_interval_ms = 100U
    };
    GError *error = NULL;
    fixture->service = mc_service_register_with_options(fixture->connection,
        &fixture->roots, &options, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->service);

    gboolean found = FALSE;
    gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    while (!found && g_get_monotonic_time() < deadline) {
        GVariant *reply = call_method(fixture, "GetGraphicsDevices",
                                      g_variant_new("()"), &error);
        g_assert_no_error(error);
        g_assert_nonnull(reply);
        found = graphics_reply_has_switcheroo(reply);
        g_variant_unref(reply);
        if (!found) g_usleep(10000U);
    }
    g_assert_true(found);

    GVariant *reply = call_method(fixture, "GetCapabilities",
                                  g_variant_new("()"), &error);
    g_assert_no_error(error);
    GVariant *capabilities = g_variant_get_child_value(reply, 0U);
    gboolean launch_capability = FALSE;
    GVariantIter iter;
    const gchar *capability = NULL;
    g_variant_iter_init(&iter, capabilities);
    while (g_variant_iter_next(&iter, "&s", &capability))
        if (g_strcmp0(capability, "graphics.switcheroo-launch-metadata") == 0)
            launch_capability = TRUE;
    g_assert_true(launch_capability);
    g_variant_unref(capabilities);
    g_variant_unref(reply);

    stop_switcheroo_mock(fixture->connection, provider_registration,
                         provider_node);
    gint64 stale_deadline = g_get_monotonic_time() +
                            2200 * G_TIME_SPAN_MILLISECOND;
    while (g_get_monotonic_time() < stale_deadline) {
        while (g_main_context_iteration(g_main_context_default(), FALSE)) {}
        g_usleep(10000U);
    }
    reply = call_method(fixture, "GetGraphicsDevices", g_variant_new("()"),
                        &error);
    g_assert_no_error(error);
    g_assert_true(graphics_reply_has_stale_switcheroo(reply));
    g_variant_unref(reply);
    reply = call_method(fixture, "GetCapabilities", g_variant_new("()"),
                        &error);
    g_assert_no_error(error);
    capabilities = g_variant_get_child_value(reply, 0U);
    launch_capability = FALSE;
    g_variant_iter_init(&iter, capabilities);
    while (g_variant_iter_next(&iter, "&s", &capability))
        if (g_strcmp0(capability, "graphics.switcheroo-launch-metadata") == 0)
            launch_capability = TRUE;
    g_assert_false(launch_capability);
    g_variant_unref(capabilities);
    g_variant_unref(reply);

    start_switcheroo_mock(fixture->connection, &provider_registration,
                          &provider_node);
    found = FALSE;
    deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    while (!found && g_get_monotonic_time() < deadline) {
        reply = call_method(fixture, "GetGraphicsDevices",
                            g_variant_new("()"), &error);
        g_assert_no_error(error);
        found = graphics_reply_has_switcheroo(reply);
        g_variant_unref(reply);
        if (!found) g_usleep(10000U);
    }
    g_assert_true(found);

    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    stop_switcheroo_mock(fixture->connection, provider_registration,
                         provider_node);
    g_assert_true(g_dbus_connection_flush_sync(fixture->connection, NULL,
                                               &error));
    g_assert_no_error(error);
    for (guint i = 0; i < 10U; i++) {
        while (g_main_context_iteration(g_main_context_default(), FALSE)) {}
        g_usleep(10000U);
    }
}

static void test_switcheroo_parsing(void)
{
    const gchar *environment[] = {"DRI_PRIME", "pci-0000_01_00_0"};
    GVariant *raw = switcheroo_properties(1U, environment,
                                          G_N_ELEMENTS(environment));
    GError *error = NULL;
    GVariant *devices = mc_switcheroo_devices(raw, &error);
    g_assert_no_error(error);
    g_assert_nonnull(devices);
    g_assert_true(g_variant_is_of_type(devices,
                                      G_VARIANT_TYPE("a(sa{sv})")));
    g_assert_cmpuint(g_variant_n_children(devices), ==, 1U);
    const gchar *id = NULL;
    GVariant *properties = NULL;
    g_variant_get_child(devices, 0, "(&s@a{sv})", &id, &properties);
    g_assert_cmpstr(id, ==, "switcheroo:0");
    const gchar *name = NULL;
    const gchar *provider = NULL;
    gboolean is_default = TRUE;
    g_assert_true(g_variant_lookup(properties, "gpu-name", "&s", &name));
    g_assert_cmpstr(name, ==, "Synthetic Discrete GPU");
    g_assert_true(g_variant_lookup(properties, "provider", "&s", &provider));
    g_assert_cmpstr(provider, ==, "switcheroo-control");
    g_assert_true(g_variant_lookup(properties, "is-default", "b", &is_default));
    g_assert_false(is_default);
    GVariant *pairs = g_variant_lookup_value(properties, "launch-environment",
                                               G_VARIANT_TYPE("a(ss)"));
    g_assert_nonnull(pairs);
    const gchar *key = NULL, *value = NULL;
    g_variant_get_child(pairs, 0, "(&s&s)", &key, &value);
    g_assert_cmpstr(key, ==, "DRI_PRIME");
    g_assert_cmpstr(value, ==, "pci-0000_01_00_0");
    g_variant_unref(pairs);
    g_variant_unref(properties);
    g_variant_unref(devices);
    g_variant_unref(raw);

    raw = switcheroo_properties(2U, environment,
                                G_N_ELEMENTS(environment));
    devices = mc_switcheroo_devices(raw, &error);
    g_assert_null(devices);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_clear_error(&error);
    g_variant_unref(raw);

    const gchar *odd_environment[] = {"DRI_PRIME"};
    raw = switcheroo_properties(1U, odd_environment,
                                G_N_ELEMENTS(odd_environment));
    devices = mc_switcheroo_devices(raw, &error);
    g_assert_null(devices);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_clear_error(&error);
    g_variant_unref(raw);
}

static const gchar upower_mock_xml[] =
    "<node><interface name='org.freedesktop.UPower'>"
    "<property name='OnBattery' type='b' access='read'/>"
    "<property name='DisplayDevice' type='o' access='read'/>"
    "</interface><interface name='org.freedesktop.UPower.Device'>"
    "<property name='IsPresent' type='b' access='read'/>"
    "<property name='Percentage' type='d' access='read'/>"
    "<property name='State' type='u' access='read'/>"
    "<property name='EnergyFull' type='d' access='read'/>"
    "</interface></node>";

struct upower_mock_object { gboolean root; };

static GVariant *upower_mock_get_property(GDBusConnection *connection,
    const gchar *sender, const gchar *object_path, const gchar *interface_name,
    const gchar *property_name, GError **error, gpointer user_data)
{
    (void)connection; (void)sender; (void)object_path; (void)interface_name;
    (void)error;
    struct upower_mock_object *object = user_data;
    if (object->root && g_strcmp0(property_name, "OnBattery") == 0)
        return g_variant_ref_sink(g_variant_new_boolean(TRUE));
    if (object->root && g_strcmp0(property_name, "DisplayDevice") == 0)
        return g_variant_ref_sink(g_variant_new_object_path(
            "/org/freedesktop/UPower/devices/DisplayDevice"));
    if (!object->root && g_strcmp0(property_name, "IsPresent") == 0)
        return g_variant_ref_sink(g_variant_new_boolean(TRUE));
    if (!object->root && g_strcmp0(property_name, "Percentage") == 0)
        return g_variant_ref_sink(g_variant_new_double(81.25));
    if (!object->root && g_strcmp0(property_name, "State") == 0)
        return g_variant_ref_sink(g_variant_new_uint32(2U));
    if (!object->root && g_strcmp0(property_name, "EnergyFull") == 0)
        return g_variant_ref_sink(g_variant_new_double(70.0));
    return NULL;
}

static void start_upower_mock(GDBusConnection *connection,
                              guint registrations[2],
                              GDBusNodeInfo **node_info)
{
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_sync(connection,
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "RequestName",
        g_variant_new("(su)", "org.freedesktop.UPower", 0U),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    g_assert_no_error(error);
    guint32 request_result = 0U;
    g_variant_get(reply, "(u)", &request_result);
    g_assert_cmpuint(request_result, ==, 1U);
    g_variant_unref(reply);
    *node_info = g_dbus_node_info_new_for_xml(upower_mock_xml, &error);
    g_assert_no_error(error);
    static const GDBusInterfaceVTable vtable = {
        .get_property = upower_mock_get_property
    };
    static struct upower_mock_object root_object = { .root = TRUE };
    static struct upower_mock_object device_object = { .root = FALSE };
    registrations[0] = g_dbus_connection_register_object(connection,
        "/org/freedesktop/UPower", (*node_info)->interfaces[0], &vtable,
        &root_object, NULL, &error);
    g_assert_no_error(error);
    registrations[1] = g_dbus_connection_register_object(connection,
        "/org/freedesktop/UPower/devices/DisplayDevice",
        (*node_info)->interfaces[1], &vtable, &device_object, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpuint(registrations[0], !=, 0U);
    g_assert_cmpuint(registrations[1], !=, 0U);
}

static void stop_upower_mock(GDBusConnection *connection,
                             const guint registrations[2],
                             GDBusNodeInfo *node_info)
{
    g_dbus_connection_unregister_object(connection, registrations[0]);
    g_dbus_connection_unregister_object(connection, registrations[1]);
    (void)g_dbus_connection_call_sync(connection, "org.freedesktop.DBus",
        "/org/freedesktop/DBus", "org.freedesktop.DBus", "ReleaseName",
        g_variant_new("(s)", "org.freedesktop.UPower"),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL);
    g_dbus_node_info_unref(node_info);
}

static void test_upower_dbus_provider(struct test_fixture *fixture,
                                      gconstpointer data)
{
    (void)data;
    if (g_getenv("MC_SKIP_PROVIDER_DBUS")) {
        g_test_skip("Private GDBus Properties.GetAll has a host GLib/GIO LeakSanitizer worker allocation; parser and normal provider tests remain enabled");
        return;
    }
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    guint registrations[2] = {0U, 0U};
    GDBusNodeInfo *node_info = NULL;
    start_upower_mock(fixture->connection, registrations, &node_info);
    const struct mc_service_options options = {
        .platform_snapshot_max_age_us = 800 * G_TIME_SPAN_MILLISECOND,
        .platform_refresh_interval_ms = 100U
    };
    GError *error = NULL;
    fixture->service = mc_service_register_with_options(fixture->connection,
        &fixture->roots, &options, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->service);
    GVariant *reply = NULL;
    GVariant *status = NULL;
    gboolean available = FALSE;
    gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    while (g_get_monotonic_time() < deadline) {
        reply = call_method(fixture, "GetPowerStatus", g_variant_new("()"),
                            &error);
        g_assert_no_error(error);
        status = g_variant_get_child_value(reply, 0U);
        g_variant_lookup(status, "provider-available", "b", &available);
        if (available) break;
        g_variant_unref(status);
        g_variant_unref(reply);
        status = NULL;
        reply = NULL;
        g_usleep(10000U);
    }
    g_assert_true(available);
    gboolean on_battery = FALSE;
    gboolean battery_present = FALSE;
    gdouble percentage = 0.0;
    const gchar *state = NULL;
    g_assert_true(g_variant_lookup(status, "on-battery", "b", &on_battery));
    g_assert_true(on_battery);
    g_assert_true(g_variant_lookup(status, "battery-present", "b",
                                   &battery_present));
    g_assert_true(battery_present);
    g_assert_true(g_variant_lookup(status, "battery-percentage", "d",
                                   &percentage));
    g_assert_cmpfloat(percentage, ==, 81.25);
    g_assert_true(g_variant_lookup(status, "battery-state", "&s", &state));
    g_assert_cmpstr(state, ==, "discharging");
    g_variant_unref(status);
    g_variant_unref(reply);

    stop_upower_mock(fixture->connection, registrations, node_info);
    gint64 stale_deadline = g_get_monotonic_time() + 1000 *
                            G_TIME_SPAN_MILLISECOND;
    gboolean stale = FALSE;
    while (!stale && g_get_monotonic_time() < stale_deadline) {
        reply = call_method(fixture, "GetPowerStatus", g_variant_new("()"),
                            &error);
        g_assert_no_error(error);
        status = g_variant_get_child_value(reply, 0U);
        g_variant_lookup(status, "provider-state", "&s", &state);
        stale = g_strcmp0(state, "stale") == 0;
        if (!stale) {
            g_variant_unref(status);
            g_variant_unref(reply);
            status = NULL;
            reply = NULL;
            g_usleep(10000U);
        }
    }
    g_assert_true(stale);
    g_variant_unref(reply);
    reply = NULL;
    gboolean has_power_capability = FALSE;
    GVariantIter iter;
    const gchar *capability = NULL;
    deadline = g_get_monotonic_time() + 500 * G_TIME_SPAN_MILLISECOND;
    do {
        reply = call_method(fixture, "GetCapabilities", g_variant_new("()"),
                            &error);
        g_assert_no_error(error);
        GVariant *capabilities = g_variant_get_child_value(reply, 0U);
        has_power_capability = FALSE;
        g_variant_iter_init(&iter, capabilities);
        while (g_variant_iter_next(&iter, "&s", &capability))
            if (g_strcmp0(capability, "power.upower-status") == 0)
                has_power_capability = TRUE;
        g_variant_unref(capabilities);
        g_variant_unref(reply);
        if (has_power_capability) g_usleep(10000U);
    } while (has_power_capability && g_get_monotonic_time() < deadline);
    g_assert_false(has_power_capability);
    g_assert_true(g_variant_lookup(status, "battery-percentage", "d",
                                   &percentage));
    g_assert_cmpfloat(percentage, ==, 81.25);
    g_variant_unref(status);

    start_upower_mock(fixture->connection, registrations, &node_info);
    available = FALSE;
    deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    while (!available && g_get_monotonic_time() < deadline) {
        reply = call_method(fixture, "GetPowerStatus", g_variant_new("()"),
                            &error);
        g_assert_no_error(error);
        status = g_variant_get_child_value(reply, 0U);
        g_variant_lookup(status, "provider-state", "&s", &state);
        available = g_strcmp0(state, "fresh") == 0;
        g_variant_unref(status);
        g_variant_unref(reply);
        if (!available) g_usleep(10000U);
    }
    g_assert_true(available);
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    stop_upower_mock(fixture->connection, registrations, node_info);
    g_assert_true(g_dbus_connection_flush_sync(fixture->connection, NULL,
                                               &error));
    g_assert_no_error(error);
}

struct power_profile_mock {
    const gchar *bus_name;
    const gchar *path;
    const gchar *interface_name;
};

static GVariant *power_profile_mock_property(GDBusConnection *connection,
    const gchar *sender, const gchar *object_path, const gchar *interface_name,
    const gchar *property_name, GError **error, gpointer user_data)
{
    (void)connection; (void)sender; (void)object_path; (void)interface_name;
    (void)error;
    if (g_strcmp0(property_name, "ActiveProfile") == 0)
        return g_variant_ref_sink(g_variant_new_string("balanced"));
    if (g_strcmp0(property_name, "PerformanceDegraded") == 0)
        return g_variant_ref_sink(g_variant_new_string(""));
    if (g_strcmp0(property_name, "Profiles") == 0) {
        GVariant *properties = power_profile_properties("balanced");
        GVariant *profiles = g_variant_lookup_value(properties, "Profiles",
                                                     G_VARIANT_TYPE("aa{sv}"));
        g_variant_unref(properties);
        return profiles;
    }
    (void)user_data;
    return NULL;
}

static void start_power_profile_mock(GDBusConnection *connection,
    struct power_profile_mock *mock, guint *registration,
    GDBusNodeInfo **node_info)
{
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_sync(connection,
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "RequestName",
        g_variant_new("(su)", mock->bus_name, 0U),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    g_assert_no_error(error);
    guint32 request_result = 0U;
    g_variant_get(reply, "(u)", &request_result);
    g_assert_cmpuint(request_result, ==, 1U);
    g_variant_unref(reply);
    const gchar *xml =
        "<node><interface name='org.freedesktop.UPower.PowerProfiles'>"
        "<property name='ActiveProfile' type='s' access='read'/>"
        "<property name='PerformanceDegraded' type='s' access='read'/>"
        "<property name='Profiles' type='aa{sv}' access='read'/>"
        "</interface><interface name='net.hadess.PowerProfiles'>"
        "<property name='ActiveProfile' type='s' access='read'/>"
        "<property name='PerformanceDegraded' type='s' access='read'/>"
        "<property name='Profiles' type='aa{sv}' access='read'/>"
        "</interface></node>";
    *node_info = g_dbus_node_info_new_for_xml(xml, &error);
    g_assert_no_error(error);
    static const GDBusInterfaceVTable vtable = {
        .get_property = power_profile_mock_property
    };
    guint iface_index = g_strcmp0(mock->interface_name,
        "org.freedesktop.UPower.PowerProfiles") == 0 ? 0U : 1U;
    *registration = g_dbus_connection_register_object(connection, mock->path,
        (*node_info)->interfaces[iface_index], &vtable, mock, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpuint(*registration, !=, 0U);
}

static void stop_power_profile_mock(GDBusConnection *connection,
    const struct power_profile_mock *mock, guint registration,
    GDBusNodeInfo *node_info)
{
    g_dbus_connection_unregister_object(connection, registration);
    (void)g_dbus_connection_call_sync(connection, "org.freedesktop.DBus",
        "/org/freedesktop/DBus", "org.freedesktop.DBus", "ReleaseName",
        g_variant_new("(s)", mock->bus_name), G_VARIANT_TYPE("(u)"),
        G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL);
    g_dbus_node_info_unref(node_info);
}

static gboolean power_profile_is_fresh(GVariant *reply)
{
    GVariant *status = g_variant_get_child_value(reply, 0U);
    const gchar *state = NULL;
    gboolean fresh = g_variant_lookup(status, "provider-state", "&s", &state)
        && g_strcmp0(state, "fresh") == 0;
    g_variant_unref(status);
    return fresh;
}

static void test_power_profile_dbus_provider(struct test_fixture *fixture,
                                              gconstpointer data)
{
    (void)data;
    if (g_getenv("MC_SKIP_PROVIDER_DBUS")) {
        g_test_skip("Private Properties.GetAll tests are skipped under this host GLib/GIO sanitizer build");
        return;
    }
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    struct power_profile_mock modern = {
        "org.freedesktop.UPower.PowerProfiles",
        "/org/freedesktop/UPower/PowerProfiles",
        "org.freedesktop.UPower.PowerProfiles"
    };
    guint registration = 0U;
    GDBusNodeInfo *node_info = NULL;
    start_power_profile_mock(fixture->connection, &modern, &registration,
                             &node_info);
    const struct mc_service_options options = {
        .platform_snapshot_max_age_us = 700 * G_TIME_SPAN_MILLISECOND,
        .platform_refresh_interval_ms = 100U
    };
    GError *error = NULL;
    fixture->service = mc_service_register_with_options(fixture->connection,
        &fixture->roots, &options, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->service);

    GVariant *reply = NULL;
    gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    while (g_get_monotonic_time() < deadline) {
        reply = call_method(fixture, "GetPowerProfileStatus",
                            g_variant_new("()"), &error);
        g_assert_no_error(error);
        if (power_profile_is_fresh(reply)) break;
        g_variant_unref(reply);
        reply = NULL;
        g_usleep(10000U);
    }
    g_assert_nonnull(reply);
    g_assert_true(power_profile_is_fresh(reply));
    GVariant *status = g_variant_get_child_value(reply, 0U);
    const gchar *active = NULL;
    g_assert_true(g_variant_lookup(status, "active-profile", "&s", &active));
    g_assert_cmpstr(active, ==, "balanced");
    g_variant_unref(status);
    g_variant_unref(reply);

    stop_power_profile_mock(fixture->connection, &modern, registration,
                            node_info);
    gint64 stale_deadline = g_get_monotonic_time() + 1000 *
                            G_TIME_SPAN_MILLISECOND;
    gboolean stale = FALSE;
    while (!stale && g_get_monotonic_time() < stale_deadline) {
        reply = call_method(fixture, "GetPowerProfileStatus",
                            g_variant_new("()"), &error);
        g_assert_no_error(error);
        status = g_variant_get_child_value(reply, 0U);
        const gchar *state = NULL;
        stale = g_variant_lookup(status, "provider-state", "&s", &state) &&
            g_strcmp0(state, "stale") == 0;
        g_variant_unref(status);
        g_variant_unref(reply);
        if (!stale) g_usleep(10000U);
    }
    g_assert_true(stale);

    struct power_profile_mock legacy = {
        "net.hadess.PowerProfiles", "/net/hadess/PowerProfiles",
        "net.hadess.PowerProfiles"
    };
    start_power_profile_mock(fixture->connection, &legacy, &registration,
                             &node_info);
    reply = NULL;
    deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    while (g_get_monotonic_time() < deadline) {
        reply = call_method(fixture, "GetPowerProfileStatus",
                            g_variant_new("()"), &error);
        g_assert_no_error(error);
        if (power_profile_is_fresh(reply)) break;
        g_variant_unref(reply);
        reply = NULL;
        g_usleep(10000U);
    }
    g_assert_nonnull(reply);
    g_assert_true(power_profile_is_fresh(reply));
    g_variant_unref(reply);
    mc_service_unregister(fixture->service);
    fixture->service = NULL;
    stop_power_profile_mock(fixture->connection, &legacy, registration,
                            node_info);
}

static void test_duplicate_object_registration(struct test_fixture *fixture,
                                               gconstpointer data)
{
    (void)data;
    GError *error = NULL;
    struct mc_service *second = mc_service_register(fixture->connection,
                                                     &fixture->roots, &error);
    g_assert_null(second);
    g_assert_nonnull(error);
    g_clear_error(&error);
}

static void test_missing_platform_data(struct test_fixture *fixture,
                                      gconstpointer data)
{
    (void)data;
    gchar *product = g_build_filename(fixture->sysfs_root,
        "class/dmi/id/product_name", NULL);
    g_assert_cmpint(g_unlink(product), ==, 0);
    g_free(product);
    GVariant *properties = mc_platform_properties(&fixture->roots);
    g_assert_null(g_variant_lookup_value(properties, "product-name", NULL));
    g_variant_unref(properties);

    GVariant *caps = mc_platform_capabilities(&fixture->roots);
    gboolean found = FALSE;
    GVariantIter iter;
    const gchar *item = NULL;
    g_variant_iter_init(&iter, caps);
    while (g_variant_iter_next(&iter, "&s", &item))
        if (g_strcmp0(item, "platform.dmi") == 0) found = TRUE;
    /* sys_vendor remains present, so the DMI group remains available. */
    g_assert_true(found);
    g_variant_unref(caps);
}

static void test_bounded_malformed_platform_file(
    struct test_fixture *fixture, gconstpointer data)
{
    (void)data;
    gchar *path = g_build_filename(fixture->sysfs_root,
        "class/dmi/id/product_name", NULL);
    gchar oversized[4098];
    memset(oversized, 'X', sizeof(oversized) - 1U);
    oversized[sizeof(oversized) - 1U] = '\0';
    g_assert_true(g_file_set_contents(path, oversized,
        (gssize)(sizeof(oversized) - 1U), NULL));
    GVariant *properties = mc_platform_properties(&fixture->roots);
    g_assert_null(g_variant_lookup_value(properties, "product-name", NULL));
    g_variant_unref(properties);

    const gchar invalid_utf8[] = {(gchar)0xff, '\n'};
    g_assert_true(g_file_set_contents(path, invalid_utf8,
                                      sizeof(invalid_utf8), NULL));
    properties = mc_platform_properties(&fixture->roots);
    g_assert_null(g_variant_lookup_value(properties, "product-name", NULL));
    g_variant_unref(properties);
    g_free(path);
}

static void test_introspection_xml_matches_api(struct test_fixture *fixture,
                                                gconstpointer data)
{
    (void)fixture;
    (void)data;
    gchar *path = g_build_filename(MC_SOURCE_DIR, "data",
        "org.maccontrol.Maccontrold1.xml", NULL);
    gchar *file_xml = NULL;
    gsize file_length = 0U;
    GError *error = NULL;
    g_assert_true(g_file_get_contents(path, &file_xml, &file_length, &error));
    g_assert_no_error(error);
    GDBusNodeInfo *file_info = g_dbus_node_info_new_for_xml(file_xml, &error);
    g_assert_no_error(error);
    GDBusNodeInfo *runtime_info = g_dbus_node_info_new_for_xml(
        mc_service_introspection_xml(), &error);
    g_assert_no_error(error);
    GString *file_normalized = g_string_new(NULL);
    GString *runtime_normalized = g_string_new(NULL);
    g_dbus_node_info_generate_xml(file_info, 0U, file_normalized);
    g_dbus_node_info_generate_xml(runtime_info, 0U, runtime_normalized);
    g_assert_cmpstr(file_normalized->str, ==, runtime_normalized->str);
    g_string_free(file_normalized, TRUE);
    g_string_free(runtime_normalized, TRUE);
    g_dbus_node_info_unref(file_info);
    g_dbus_node_info_unref(runtime_info);
    g_free(file_xml);
    g_free(path);
    (void)file_length;
}

static void test_monotonic_observation_freshness(void)
{
    g_assert_null(mc_observation_new(0));
    g_assert_null(mc_observation_new(-1));
    struct mc_observation *observation = mc_observation_new(1000);
    g_assert_nonnull(observation);
    GVariant *value = NULL;
    gint64 age = 0;
    g_assert_cmpint(mc_observation_read(observation, 10000, &value, &age),
                    ==, MC_OBSERVATION_UNAVAILABLE);
    g_assert_null(value);
    g_assert_cmpint(age, ==, -1);

    g_assert_false(mc_observation_update(observation,
        g_variant_new_string("bad timestamp"), 0));
    g_assert_true(mc_observation_update(observation,
        g_variant_new_string("fresh"), 10000));
    g_assert_cmpint(mc_observation_read(observation, 11000, &value, &age),
                    ==, MC_OBSERVATION_FRESH);
    g_assert_cmpint(age, ==, 1000);
    const gchar *text = NULL;
    g_variant_get(value, "&s", &text);
    g_assert_cmpstr(text, ==, "fresh");
    g_variant_unref(value);

    /* Out-of-order provider completions cannot replace newer data. */
    g_assert_false(mc_observation_update(observation,
        g_variant_new_string("late stale result"), 9999));
    g_assert_cmpint(mc_observation_read(observation, 11001, &value, &age),
                    ==, MC_OBSERVATION_STALE);
    g_assert_null(value);
    g_assert_cmpint(age, ==, 1001);
    g_assert_cmpint(mc_observation_read(observation, 9999, &value, &age),
                    ==, MC_OBSERVATION_UNAVAILABLE);
    g_assert_null(value);
    g_assert_cmpint(age, ==, -1);

    g_assert_true(mc_observation_update(observation,
        g_variant_new_uint32(42), 12000));
    g_assert_cmpint(mc_observation_read(observation, 12001, &value, &age),
                    ==, MC_OBSERVATION_FRESH);
    guint32 number = 0;
    g_variant_get(value, "u", &number);
    g_assert_cmpuint(number, ==, 42U);
    g_variant_unref(value);
    mc_observation_free(observation);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add("/dbus/version-signature", struct test_fixture, NULL,
        setup_fixture, test_version_signature, teardown_fixture);
    g_test_add("/dbus/platform-capabilities", struct test_fixture, NULL,
        setup_fixture, test_platform_and_capabilities, teardown_fixture);
    g_test_add("/dbus/stale-platform-explicit", struct test_fixture, NULL,
        setup_fixture, test_stale_platform_is_explicit_on_dbus, teardown_fixture);
    g_test_add("/dbus/unavailable-providers", struct test_fixture, NULL,
        setup_fixture, test_unavailable_providers_are_explicit,
        teardown_fixture);
    g_test_add("/dbus/graphics-runtime-safe", struct test_fixture, NULL,
        setup_fixture, test_graphics_runtime_safety, teardown_fixture);
    g_test_add("/dbus/display-backlight-observations", struct test_fixture,
        NULL, setup_fixture, test_display_backlight_observations,
        teardown_fixture);
    g_test_add("/dbus/cpu-power-observations", struct test_fixture, NULL,
        setup_fixture, test_cpu_power_sysfs_observations, teardown_fixture);
    g_test_add("/dbus/battery-charge-threshold-readback",
        struct test_fixture, NULL, setup_fixture,
        test_battery_charge_threshold_readback, teardown_fixture);
    g_test_add_func("/providers/policy-service-diagnostics",
                    test_policy_service_diagnostics);
    g_test_add("/dbus/policy-status-provider-unavailable",
        struct test_fixture, NULL, setup_fixture,
        test_policy_status_provider_unavailable, teardown_fixture);
    g_test_add("/dbus/policy-status-active-manager",
        struct test_fixture, NULL, setup_fixture,
        test_policy_status_active_manager, teardown_fixture);
    g_test_add("/dbus/unregister-pending-policy-query",
        struct test_fixture, NULL, setup_fixture,
        test_unregister_cancels_pending_policy_query, teardown_fixture);
    g_test_add("/dbus/malformed-unsupported", struct test_fixture, NULL,
        setup_fixture, test_malformed_and_unsupported_calls, teardown_fixture);
    g_test_add_func("/providers/switcheroo-bounds",
                    test_switcheroo_parsing);
    g_test_add_func("/providers/upower-bounds", test_upower_parsing);
    g_test_add_func("/providers/power-profile-bounds",
                    test_power_profile_parsing);
    g_test_add("/providers/switcheroo-dbus", struct test_fixture, NULL,
        setup_fixture, test_switcheroo_dbus_provider, teardown_fixture);
    g_test_add("/providers/upower-dbus", struct test_fixture, NULL,
        setup_fixture, test_upower_dbus_provider, teardown_fixture);
    g_test_add("/providers/power-profile-dbus", struct test_fixture, NULL,
        setup_fixture, test_power_profile_dbus_provider, teardown_fixture);
    g_test_add("/dbus/duplicate-object", struct test_fixture, NULL,
        setup_fixture, test_duplicate_object_registration, teardown_fixture);
    g_test_add("/platform/missing-data", struct test_fixture, NULL,
        setup_fixture, test_missing_platform_data, teardown_fixture);
    g_test_add("/platform/bounds-malformed", struct test_fixture, NULL,
        setup_fixture, test_bounded_malformed_platform_file, teardown_fixture);
    g_test_add("/dbus/introspection-parity", struct test_fixture, NULL,
        setup_fixture, test_introspection_xml_matches_api, teardown_fixture);
    g_test_add_func("/provider/monotonic-freshness",
                    test_monotonic_observation_freshness);
    return g_test_run();
}
