#include "topology.h"

#include <math.h>

static void test_valid_clones_and_modes(void)
{
    const gchar *clone_outputs[] = {"DP-1", "DP-2"};
    const gchar *builtin_output[] = {"eDP-1"};
    const McTopologyMonitor monitors[] = {
        {"Built-in", 0, 0, 2880, 1800, TRUE, TRUE, 0, FALSE, FALSE, 1,
         builtin_output, 0, 0},
        {"Projector", 2880, 0, 1920, 1080, TRUE, FALSE, 90, FALSE, FALSE, 2,
         clone_outputs, 0, 0}
    };
    const McTopologyOutput outputs[] = {
        {"eDP-1", 1, 0, TRUE, "2880x1800", NULL, NULL},
        {"DP-1", 1, 1, TRUE, "1920x1080", "GPU0", NULL},
        {"DP-2", 1, 2, TRUE, "1280x720", "GPU0", NULL}
    };
    const McTopologyMode modes[] = {
        {"2880x1800", 2880, 1800, 297000000, 3000, 1830},
        {"1920x1080", 1920, 1080, 148500000, 2200, 1125},
        {"1280x720", 1280, 720, 74250000, 1650, 750}
    };
    const McTopologyProvider providers[] = {{"GPU0"}};
    McTopologyInput input = {monitors, G_N_ELEMENTS(monitors), outputs,
        G_N_ELEMENTS(outputs), modes, G_N_ELEMENTS(modes), providers,
        G_N_ELEMENTS(providers), 1, 5};
    GError *error = NULL;
    g_assert_true(mc_topology_validate(&input, &error));
    g_assert_no_error(error);
    g_assert_true(fabs(mc_topology_mode_rate_hz(&modes[0]) - 54.098) < 0.01);
}

static void test_missing_edid_does_not_affect_topology(void)
{
    const gchar *output_name[] = {"DP-1"};
    const McTopologyMonitor monitor = {"Monitor-0", -1920, 0, 1920, 1080,
                                       TRUE, FALSE, 0, FALSE, FALSE, 1,
                                       output_name, 0, 0};
    const McTopologyOutput output = {"DP-1", 0, 0, FALSE, NULL, NULL, NULL};
    McTopologyInput input = {&monitor, 1, &output, 1, NULL, 0, NULL, 0, 0, 0};
    GError *error = NULL;
    g_assert_true(mc_topology_validate(&input, &error));
    g_assert_no_error(error);
}

static void assert_invalid(const McTopologyInput *input)
{
    GError *error = NULL;
    g_assert_false(mc_topology_validate(input, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_clear_error(&error);
}

static void test_reject_bad_names_and_counts(void)
{
    McTopologyMonitor dup_monitors[] = {
        {"same", 0, 0, 100, 100, TRUE, FALSE, 0, FALSE, FALSE, 1, NULL, 0, 0},
        {"same", 100, 0, 100, 100, TRUE, FALSE, 0, FALSE, FALSE, 1, NULL, 0, 0}
    };
    McTopologyInput input = {dup_monitors, 2, NULL, 0, NULL, 0, NULL, 0, 0, 0};
    assert_invalid(&input);
    gchar long_name[MC_TOPOLOGY_NAME_MAX_BYTES + 2U];
    for (gsize i = 0; i < sizeof(long_name) - 1U; i++) long_name[i] = 'x';
    long_name[sizeof(long_name) - 1U] = '\0';
    McTopologyOutput output = {long_name, 0, 0, FALSE, NULL, NULL, NULL};
    input = (McTopologyInput){NULL, 0, &output, 1, NULL, 0, NULL, 0, 0, 0};
    assert_invalid(&input);
    input = (McTopologyInput){NULL, MC_TOPOLOGY_MAX_MONITORS + 1U,
        NULL, 0, NULL, 0, NULL, 0, 0, 0};
    assert_invalid(&input);
}

static void test_reject_bad_geometry_and_rates(void)
{
    McTopologyMonitor monitor = {"overflow", G_MAXINT - 2, 0, 100, 10,
                                 TRUE, FALSE, 0, FALSE, FALSE, 1, NULL, 0, 0};
    McTopologyInput input = {&monitor, 1, NULL, 0, NULL, 0, NULL, 0, 0, 0};
    assert_invalid(&input);
    McTopologyMode bad = {"bad-rate", 100, 100, G_MAXUINT64,
        G_MAXUINT, 1};
    input = (McTopologyInput){NULL, 0, NULL, 0, &bad, 1, NULL, 0, 0, 0};
    assert_invalid(&input);
    bad = (McTopologyMode){"zero", 100, 100, 0, 100, 100};
    assert_invalid(&input);
    bad = (McTopologyMode){"timing-unavailable", 100, 100, 0, 0, 0};
    input = (McTopologyInput){NULL, 0, NULL, 0, &bad, 1, NULL, 0, 0, 0};
    GError *error = NULL;
    g_assert_true(mc_topology_validate(&input, &error));
    g_assert_no_error(error);
    g_assert_false(mc_topology_mode_timing_available(&bad));
    g_assert_cmpfloat(mc_topology_mode_rate_hz(&bad), ==, 0.0);
}

static void test_reject_dangling_topology_references(void)
{
    const gchar *missing_output[] = {"HDMI-9"};
    const McTopologyMonitor monitor = {"Display", 0, 0, 800, 600, TRUE,
                                       FALSE, 0, FALSE, FALSE, 1,
                                       missing_output, 0, 0};
    const McTopologyOutput output = {"DP-1", 1, 0, FALSE, NULL, "GPU-missing", NULL};
    const McTopologyProvider provider = {"GPU0"};
    McTopologyInput input = {&monitor, 1, &output, 1, NULL, 0,
                             &provider, 1, 0, 0};
    assert_invalid(&input);
    const gchar *known_output[] = {"DP-1"};
    McTopologyMonitor valid_monitor = {"Display", 0, 0, 800, 600, TRUE,
                                       FALSE, 0, FALSE, FALSE, 1, known_output, 0, 0};
    input.monitors = &valid_monitor;
    assert_invalid(&input);
}

static void test_reject_invalid_observed_modes_and_rotation(void)
{
    const gchar *outputs[] = {"DP-1"};
    McTopologyMonitor monitor = {"Display", 0, 0, 1024, 768, TRUE,
        FALSE, 45, FALSE, FALSE, 1, outputs, 0, 0};
    McTopologyOutput output = {"DP-1", 1, 0, TRUE, "missing", NULL, NULL};
    const McTopologyMode mode = {"known", 1024, 768, 65000000, 1344, 806};
    McTopologyInput input = {&monitor, 1, &output, 1, &mode, 1, NULL, 0, 0, 0};
    assert_invalid(&input);
    monitor.rotation_degrees = 0;
    output.current_mode = "missing";
    assert_invalid(&input);
    output.current_mode = "known";
    GError *error = NULL;
    g_assert_true(mc_topology_validate(&input, &error));
    g_assert_no_error(error);

    const McTopologyMode modes[] = {
        {"first", 1024, 768, 65000000, 1344, 806},
        {"second", 800, 600, 40000000, 1056, 628}
    };
    const McTopologyOutput output_records[] = {
        {"DP-1", 1, 0, TRUE, "first", NULL, NULL},
        {"DP-2", 1, 1, TRUE, "first", NULL, NULL}
    };
    input = (McTopologyInput){NULL, 0, output_records, 2, modes, 2,
                              NULL, 0, 0, 0};
    assert_invalid(&input);
}

static void test_reported_physical_size_is_only_a_dpi_estimate(void)
{
    McTopologyMonitor monitor = {"Retina", 0, 0, 2880, 1800, TRUE, TRUE,
        0, FALSE, FALSE, 1, NULL, 330, 206};
    gdouble dpi_x = 0.0, dpi_y = 0.0;
    g_assert_true(mc_topology_reported_dpi(&monitor, &dpi_x, &dpi_y));
    g_assert_cmpfloat_with_epsilon(dpi_x, 221.6727, 0.01);
    g_assert_cmpfloat_with_epsilon(dpi_y, 221.9417, 0.01);
    monitor.physical_width_mm = 0;
    g_assert_false(mc_topology_reported_dpi(&monitor, &dpi_x, &dpi_y));
    monitor.physical_width_mm = 1;
    g_assert_false(mc_topology_reported_dpi(&monitor, &dpi_x, &dpi_y));
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/topology/valid-clones-modes", test_valid_clones_and_modes);
    g_test_add_func("/topology/missing-edid", test_missing_edid_does_not_affect_topology);
    g_test_add_func("/topology/bad-names-counts", test_reject_bad_names_and_counts);
    g_test_add_func("/topology/bad-geometry-rates", test_reject_bad_geometry_and_rates);
    g_test_add_func("/topology/dangling-references", test_reject_dangling_topology_references);
    g_test_add_func("/topology/invalid-observed-mode", test_reject_invalid_observed_modes_and_rotation);
    g_test_add_func("/topology/reported-dpi-estimate", test_reported_physical_size_is_only_a_dpi_estimate);
    return g_test_run();
}
