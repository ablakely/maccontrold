#include "topology_variant.h"

#include <string.h>

static void test_typed_snapshot_and_geometry(void)
{
    const gchar *output_names[] = {"DP-1"};
    const McTopologyMonitor monitors[] = {{
        "Monitor-0", -100, 0, 100, 100, TRUE, TRUE, 90, TRUE, FALSE, 1,
        output_names, 100, 100
    }};
    const McTopologyOutput outputs[] = {{
        "DP-1", 1, 0, TRUE, "mode60", "GPU0", "non-identity"
    }};
    const McTopologyMode modes[] = {{
        "mode60", 1920, 1080, 148500000, 2200, 1125
    }};
    const McTopologyProvider providers[] = {{"GPU0"}};
    const McTopologyInput input = {monitors, 1, outputs, 1, modes, 1,
                                   providers, 1, 1, 5};
    GError *error = NULL;
    GVariant *snapshot = mc_topology_to_variant(&input, &error);
    g_assert_no_error(error);
    g_assert_nonnull(snapshot);
    g_assert_true(g_variant_is_of_type(snapshot, G_VARIANT_TYPE("a{sv}")));
    GVariant *monitor_array = g_variant_lookup_value(snapshot, "monitors",
        G_VARIANT_TYPE("a(sa{sv})"));
    g_assert_nonnull(monitor_array);
    g_assert_cmpuint(g_variant_n_children(monitor_array), ==, 1U);
    GVariant *screen_x = g_variant_lookup_value(snapshot, "screen-x",
                                                 G_VARIANT_TYPE_INT32);
    GVariant *screen_width = g_variant_lookup_value(snapshot, "screen-width",
                                                     G_VARIANT_TYPE_UINT32);
    g_assert_cmpint(g_variant_get_int32(screen_x), ==, -100);
    g_assert_cmpuint(g_variant_get_uint32(screen_width), ==, 100U);
    GVariant *monitor_tuple = g_variant_get_child_value(monitor_array, 0);
    GVariant *monitor_properties = g_variant_get_child_value(monitor_tuple, 1);
    GVariant *physical_width = g_variant_lookup_value(monitor_properties,
        "reported-physical-width-mm", G_VARIANT_TYPE_UINT32);
    GVariant *estimated_dpi = g_variant_lookup_value(monitor_properties,
        "estimated-dpi-x", G_VARIANT_TYPE_DOUBLE);
    g_assert_cmpuint(g_variant_get_uint32(physical_width), ==, 100U);
    g_assert_cmpfloat_with_epsilon(g_variant_get_double(estimated_dpi), 25.4, 0.001);
    g_variant_unref(estimated_dpi);
    g_variant_unref(physical_width);
    g_variant_unref(monitor_properties);
    g_variant_unref(monitor_tuple);
    GVariant *randr_major = g_variant_lookup_value(snapshot, "randr-major",
                                                    G_VARIANT_TYPE_UINT32);
    GVariant *randr_minor = g_variant_lookup_value(snapshot, "randr-minor",
                                                    G_VARIANT_TYPE_UINT32);
    g_assert_cmpuint(g_variant_get_uint32(randr_major), ==, 1U);
    g_assert_cmpuint(g_variant_get_uint32(randr_minor), ==, 5U);
    GVariant *output_array = g_variant_lookup_value(snapshot, "outputs",
        G_VARIANT_TYPE("a(sa{sv})"));
    GVariant *output_tuple = g_variant_get_child_value(output_array, 0);
    GVariant *output_properties = g_variant_get_child_value(output_tuple, 1);
    GVariant *mode_array = g_variant_lookup_value(output_properties, "modes",
        G_VARIANT_TYPE("a(sa{sv})"));
    g_assert_cmpuint(g_variant_n_children(mode_array), ==, 1U);
    GVariant *mode_tuple = g_variant_get_child_value(mode_array, 0);
    GVariant *mode_properties = g_variant_get_child_value(mode_tuple, 1);
    GVariant *rate = g_variant_lookup_value(mode_properties, "refresh-hz",
                                             G_VARIANT_TYPE_DOUBLE);
    g_assert_cmpfloat_with_epsilon(g_variant_get_double(rate), 60.0, 0.01);
    GVariant *transform = g_variant_lookup_value(output_properties,
        "current-transform-state", G_VARIANT_TYPE_STRING);
    g_assert_cmpstr(g_variant_get_string(transform, NULL), ==, "non-identity");
    g_variant_unref(transform);
    g_variant_unref(rate);
    g_variant_unref(mode_properties);
    g_variant_unref(mode_tuple);
    g_variant_unref(mode_array);
    g_variant_unref(output_properties);
    g_variant_unref(output_tuple);
    g_variant_unref(output_array);
    g_variant_unref(screen_width);
    g_variant_unref(screen_x);
    g_variant_unref(randr_minor);
    g_variant_unref(randr_major);
    g_variant_unref(monitor_array);
    g_variant_unref(snapshot);
}

static void test_identifier_limit(void)
{
    gchar name[MC_TOPOLOGY_NAME_MAX_BYTES + 1U];
    memset(name, 'o', sizeof(name) - 1U);
    name[sizeof(name) - 1U] = '\0';
    const McTopologyOutput output = {name, 0, 0, FALSE, NULL, NULL, NULL};
    const McTopologyInput input = {NULL, 0, &output, 1, NULL, 0, NULL, 0, 0, 0};
    GError *error = NULL;
    g_assert_null(mc_topology_to_variant(&input, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_clear_error(&error);
}

static void test_unavailable_mode_refresh_is_explicit(void)
{
    const McTopologyOutput output = {
        "screen", 1, 0, TRUE, "1440x900", NULL, NULL
    };
    const McTopologyMode mode = {"1440x900", 1440, 900, 0, 0, 0};
    const McTopologyInput input = {NULL, 0, &output, 1, &mode, 1,
                                   NULL, 0, 1, 5};
    GError *error = NULL;
    GVariant *snapshot = mc_topology_to_variant(&input, &error);
    g_assert_no_error(error);
    g_assert_nonnull(snapshot);
    GVariant *outputs = g_variant_lookup_value(snapshot, "outputs",
        G_VARIANT_TYPE("a(sa{sv})"));
    GVariant *output_tuple = g_variant_get_child_value(outputs, 0);
    GVariant *properties = g_variant_get_child_value(output_tuple, 1);
    GVariant *modes = g_variant_lookup_value(properties, "modes",
        G_VARIANT_TYPE("a(sa{sv})"));
    GVariant *mode_tuple = g_variant_get_child_value(modes, 0);
    GVariant *mode_properties = g_variant_get_child_value(mode_tuple, 1);
    GVariant *available = g_variant_lookup_value(mode_properties,
        "refresh-available", G_VARIANT_TYPE_BOOLEAN);
    g_assert_nonnull(available);
    g_assert_false(g_variant_get_boolean(available));
    g_assert_null(g_variant_lookup_value(mode_properties, "refresh-hz",
                                         G_VARIANT_TYPE_DOUBLE));
    g_variant_unref(available);
    g_variant_unref(mode_properties);
    g_variant_unref(mode_tuple);
    g_variant_unref(modes);
    g_variant_unref(properties);
    g_variant_unref(output_tuple);
    g_variant_unref(outputs);
    g_variant_unref(snapshot);
}

static void test_encoded_response_limit(void)
{
    McTopologyOutput outputs[MC_TOPOLOGY_MAX_OUTPUTS];
    McTopologyMode modes[MC_TOPOLOGY_MAX_OUTPUTS * MC_TOPOLOGY_MAX_MODES];
    gchar long_mode[MC_TOPOLOGY_NAME_MAX_BYTES + 1U];
    memset(long_mode, 'm', sizeof(long_mode) - 1U);
    long_mode[sizeof(long_mode) - 1U] = '\0';
    for (gsize i = 0; i < G_N_ELEMENTS(modes); i++)
        modes[i] = (McTopologyMode){long_mode, 1, 1, 60, 1, 1};
    for (gsize i = 0; i < G_N_ELEMENTS(outputs); i++) {
        static gchar output_names[MC_TOPOLOGY_MAX_OUTPUTS][16];
        g_snprintf(output_names[i], sizeof(output_names[i]), "output-%02zu", i);
        outputs[i] = (McTopologyOutput){output_names[i],
            MC_TOPOLOGY_MAX_MODES, (guint)(i * MC_TOPOLOGY_MAX_MODES),
            FALSE, NULL, NULL, NULL};
    }
    const McTopologyInput input = {NULL, 0, outputs, G_N_ELEMENTS(outputs),
        modes, G_N_ELEMENTS(modes), NULL, 0, 0, 0};
    GError *error = NULL;
    g_assert_null(mc_topology_to_variant(&input, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE);
    g_clear_error(&error);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/topology-variant/typed-snapshot", test_typed_snapshot_and_geometry);
    g_test_add_func("/topology-variant/identifier-bound", test_identifier_limit);
    g_test_add_func("/topology-variant/unknown-mode-refresh",
                    test_unavailable_mode_refresh_is_explicit);
    g_test_add_func("/topology-variant/response-bound", test_encoded_response_limit);
    return g_test_run();
}
