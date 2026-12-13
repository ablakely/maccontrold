#include "xrandr_snapshot.h"
#include "session_display_probe.h"

#include <X11/extensions/Xrandr.h>
#include <string.h>

static gint server_major = 1;
static gint server_minor = 5;
static gboolean extension_available = TRUE;
static gboolean oversized_resources;
static gboolean malformed_mode_timing;
static gboolean dangling_monitor_output;
static gboolean invalid_transform;
static gboolean zero_rotation;
static gboolean explicit_zero_rotation;
static gboolean nonidentity_crtc_transform;
static const gchar *resource_manager_string = "Xft.dpi: 144.0\n";
static guint current_resources_calls;
static guint legacy_resources_calls;

char *XResourceManagerString(Display *display)
{
    (void)display;
    return (char *)resource_manager_string;
}

Bool XRRQueryExtension(Display *display, int *event_base, int *error_base)
{
    (void)display;
    *event_base = 0;
    *error_base = 0;
    return extension_available;
}

Status XRRQueryVersion(Display *display, int *major, int *minor)
{
    (void)display;
    *major = server_major;
    *minor = server_minor;
    return True;
}

static XRRScreenResources *make_screen_resources(Window root)
{
    g_assert_cmpuint(root, ==, 99U);
    XRRScreenResources *resources = g_new0(XRRScreenResources, 1);
    resources->ncrtc = 1;
    resources->crtcs = g_new(RRCrtc, 1);
    resources->crtcs[0] = 2;
    resources->noutput = oversized_resources ? 65 : 1;
    resources->outputs = g_new(RROutput, resources->noutput);
    resources->outputs[0] = 1;
    resources->nmode = 1;
    resources->modes = g_new0(XRRModeInfo, 1);
    resources->modes[0] = (XRRModeInfo){
        .id = 10, .width = 1920, .height = 1080,
        .dotClock = malformed_mode_timing ? 0 : 148500000,
        .hTotal = 2200, .vTotal = 1125,
        .name = "1920x1080", .nameLength = 9
    };
    return resources;
}

XRRScreenResources *XRRGetScreenResourcesCurrent(Display *display, Window root)
{
    (void)display;
    g_assert_true(server_major > 1 || server_minor >= 3);
    current_resources_calls++;
    return make_screen_resources(root);
}

XRRScreenResources *XRRGetScreenResources(Display *display, Window root)
{
    (void)display;
    g_assert_true(server_major == 1 && server_minor < 3);
    legacy_resources_calls++;
    return make_screen_resources(root);
}

void XRRFreeScreenResources(XRRScreenResources *resources)
{
    if (!resources) return;
    g_free(resources->crtcs);
    g_free(resources->outputs);
    g_free(resources->modes);
    g_free(resources);
}

XRROutputInfo *XRRGetOutputInfo(Display *display,
                                XRRScreenResources *resources,
                                RROutput output)
{
    (void)display;
    (void)resources;
    g_assert_true(output == 1U || output == 88U);
    XRROutputInfo *info = g_new0(XRROutputInfo, 1);
    info->crtc = 2;
    info->name = g_strdup("DP-1");
    info->nameLen = 4;
    info->connection = RR_Connected;
    info->nmode = 1;
    info->modes = g_new(RRMode, 1);
    info->modes[0] = 10;
    return info;
}

void XRRFreeOutputInfo(XRROutputInfo *info)
{
    if (!info) return;
    g_free(info->name);
    g_free(info->modes);
    g_free(info);
}

XRRCrtcInfo *XRRGetCrtcInfo(Display *display,
                            XRRScreenResources *resources, RRCrtc crtc)
{
    (void)display;
    (void)resources;
    g_assert_cmpuint(crtc, ==, 2U);
    XRRCrtcInfo *info = g_new0(XRRCrtcInfo, 1);
    info->x = 0;
    info->y = 0;
    info->width = 1080;
    info->height = 1920;
    info->mode = 10;
    info->rotation = zero_rotation ? 0 : explicit_zero_rotation
        ? RR_Rotate_0 : invalid_transform
        ? RR_Rotate_0 | RR_Rotate_90 : RR_Rotate_90 | RR_Reflect_X;
    info->noutput = 1;
    info->outputs = g_new(RROutput, 1);
    info->outputs[0] = 1;
    return info;
}

Status XRRGetCrtcTransform(Display *display, RRCrtc crtc,
                           XRRCrtcTransformAttributes **attributes)
{
    (void)display;
    g_assert_cmpuint(crtc, ==, 2U);
    *attributes = g_new0(XRRCrtcTransformAttributes, 1);
    (*attributes)->currentTransform.matrix[0][0] = 1 << 16;
    (*attributes)->currentTransform.matrix[1][1] = 1 << 16;
    (*attributes)->currentTransform.matrix[2][2] = 1 << 16;
    if (nonidentity_crtc_transform)
        (*attributes)->currentTransform.matrix[0][0] = 2 << 16;
    return 1;
}

void XRRFreeCrtcInfo(XRRCrtcInfo *info)
{
    if (!info) return;
    g_free(info->outputs);
    g_free(info);
}

XRRMonitorInfo *XRRGetMonitors(Display *display, Window root,
                               Bool get_active, int *count)
{
    (void)display;
    g_assert_cmpuint(root, ==, 99U);
    g_assert_true(get_active);
    *count = 1;
    XRRMonitorInfo *monitor = g_new0(XRRMonitorInfo, 1);
    monitor->name = 7;
    monitor->primary = True;
    monitor->noutput = 1;
    monitor->x = 0;
    monitor->y = 0;
    monitor->width = 1080;
    monitor->height = 1920;
    monitor->mwidth = 330;
    monitor->mheight = 206;
    monitor->outputs = g_new(RROutput, 1);
    monitor->outputs[0] = dangling_monitor_output ? 88 : 1;
    return monitor;
}

void XRRFreeMonitors(XRRMonitorInfo *monitors)
{
    if (!monitors) return;
    g_free(monitors->outputs);
    g_free(monitors);
}

char *XGetAtomName(Display *display, Atom atom)
{
    (void)display;
    g_assert_cmpuint(atom, ==, 7U);
    return g_strdup("Built-in display");
}

int XFree(void *data)
{
    g_free(data);
    return 0;
}

static void test_randr15_snapshot(void)
{
    server_major = 1;
    server_minor = 5;
    extension_available = TRUE;
    oversized_resources = FALSE;
    GError *error = NULL;
    McXrandrSnapshot *snapshot = mc_xrandr_snapshot_new(
        (Display *)(guintptr)1U, 99U, &error);
    g_assert_no_error(error);
    g_assert_nonnull(snapshot);
    const McTopologyInput *topology = mc_xrandr_snapshot_get_topology(snapshot);
    g_assert_cmpuint(topology->randr_major, ==, 1U);
    g_assert_cmpuint(topology->randr_minor, ==, 5U);
    g_assert_cmpuint(topology->monitor_count, ==, 1U);
    g_assert_cmpstr(topology->monitors[0].name, ==, "Built-in display");
    g_assert_cmpuint(topology->monitors[0].physical_width_mm, ==, 330U);
    g_assert_cmpuint(topology->monitors[0].physical_height_mm, ==, 206U);
    g_assert_true(topology->monitors[0].primary);
    g_assert_cmpuint(topology->monitors[0].rotation_degrees, ==, 90U);
    g_assert_true(topology->monitors[0].reflected_x);
    g_assert_false(topology->monitors[0].reflected_y);
    g_assert_cmpstr(topology->outputs[0].current_mode, ==, "1920x1080");
    g_assert_cmpuint(topology->outputs[0].mode_count, ==, 1U);
    g_assert_cmpstr(topology->outputs[0].current_transform_state, ==, "identity");
    gdouble global_dpi = 0.0;
    g_assert_true(mc_xrandr_snapshot_get_global_xft_dpi(snapshot, &global_dpi));
    g_assert_cmpfloat_with_epsilon(global_dpi, 144.0, 0.001);
    mc_xrandr_snapshot_free(snapshot);

    GVariant *serialized = mc_session_display_probe_snapshot(
        (Display *)(guintptr)1U, 99U, &error);
    g_assert_no_error(error);
    g_assert_nonnull(serialized);
    gdouble serialized_dpi = 0.0;
    g_assert_true(g_variant_lookup(serialized, "global-xft-dpi", "d",
                                   &serialized_dpi));
    g_assert_cmpfloat_with_epsilon(serialized_dpi, 144.0, 0.001);
    GVariant *outputs = g_variant_lookup_value(serialized, "outputs",
        G_VARIANT_TYPE("a(sa{sv})"));
    GVariant *output_tuple = g_variant_get_child_value(outputs, 0U);
    GVariant *output_properties = g_variant_get_child_value(output_tuple, 1U);
    const gchar *transform_state = NULL;
    g_assert_true(g_variant_lookup(output_properties,
        "current-transform-state", "&s", &transform_state));
    g_assert_cmpstr(transform_state, ==, "identity");
    g_variant_unref(output_properties);
    g_variant_unref(output_tuple);
    g_variant_unref(outputs);
    g_variant_unref(serialized);
}

static void test_nonidentity_output_transform_is_reported(void)
{
    server_major = 1;
    server_minor = 5;
    extension_available = TRUE;
    nonidentity_crtc_transform = TRUE;
    GError *error = NULL;
    McXrandrSnapshot *snapshot = mc_xrandr_snapshot_new(
        (Display *)(guintptr)1U, 99U, &error);
    g_assert_no_error(error);
    g_assert_nonnull(snapshot);
    const McTopologyInput *topology = mc_xrandr_snapshot_get_topology(snapshot);
    g_assert_cmpstr(topology->outputs[0].current_transform_state, ==,
                    "non-identity");
    mc_xrandr_snapshot_free(snapshot);
    nonidentity_crtc_transform = FALSE;
}

static void test_pre_15_crtc_fallback(void)
{
    server_major = 1;
    server_minor = 4;
    GError *error = NULL;
    McXrandrSnapshot *snapshot = mc_xrandr_snapshot_new(
        (Display *)(guintptr)1U, 99U, &error);
    g_assert_no_error(error);
    g_assert_nonnull(snapshot);
    const McTopologyInput *topology = mc_xrandr_snapshot_get_topology(snapshot);
    g_assert_cmpstr(topology->monitors[0].name, ==, "crtc-2");
    g_assert_cmpuint(topology->monitors[0].rotation_degrees, ==, 90U);
    mc_xrandr_snapshot_free(snapshot);
}

static void test_randr12_uses_legacy_screen_resources(void)
{
    server_major = 1;
    server_minor = 2;
    current_resources_calls = 0U;
    legacy_resources_calls = 0U;
    GError *error = NULL;
    McXrandrSnapshot *snapshot = mc_xrandr_snapshot_new(
        (Display *)(guintptr)1U, 99U, &error);
    g_assert_no_error(error);
    g_assert_nonnull(snapshot);
    const McTopologyInput *topology = mc_xrandr_snapshot_get_topology(snapshot);
    g_assert_cmpuint(topology->randr_major, ==, 1U);
    g_assert_cmpuint(topology->randr_minor, ==, 2U);
    g_assert_cmpstr(topology->monitors[0].name, ==, "crtc-2");
    g_assert_cmpuint(current_resources_calls, ==, 0U);
    g_assert_cmpuint(legacy_resources_calls, ==, 1U);
    mc_xrandr_snapshot_free(snapshot);
}

static void test_unrotated_zero_mask(void)
{
    server_major = 1;
    server_minor = 5;
    extension_available = TRUE;
    invalid_transform = FALSE;
    zero_rotation = TRUE;
    GError *error = NULL;
    McXrandrSnapshot *snapshot = mc_xrandr_snapshot_new(
        (Display *)(guintptr)1U, 99U, &error);
    g_assert_no_error(error);
    g_assert_nonnull(snapshot);
    const McTopologyInput *topology = mc_xrandr_snapshot_get_topology(snapshot);
    g_assert_cmpuint(topology->monitors[0].rotation_degrees, ==, 0U);
    mc_xrandr_snapshot_free(snapshot);
    zero_rotation = FALSE;
    explicit_zero_rotation = TRUE;
    snapshot = mc_xrandr_snapshot_new((Display *)(guintptr)1U, 99U, &error);
    g_assert_no_error(error);
    g_assert_nonnull(snapshot);
    topology = mc_xrandr_snapshot_get_topology(snapshot);
    g_assert_cmpuint(topology->monitors[0].rotation_degrees, ==, 0U);
    mc_xrandr_snapshot_free(snapshot);
    explicit_zero_rotation = FALSE;
}

static void test_unavailable_extension_and_oversize(void)
{
    GError *error = NULL;
    extension_available = FALSE;
    g_assert_null(mc_xrandr_snapshot_new((Display *)(guintptr)1U, 99U,
                                         &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED);
    g_clear_error(&error);
    extension_available = TRUE;
    oversized_resources = TRUE;
    g_assert_null(mc_xrandr_snapshot_new((Display *)(guintptr)1U, 99U,
                                         &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED);
    g_clear_error(&error);
    oversized_resources = FALSE;
}

static void test_reject_malformed_snapshot_data(void)
{
    server_major = 1;
    server_minor = 5;
    extension_available = TRUE;
    oversized_resources = FALSE;
    GError *error = NULL;
    malformed_mode_timing = TRUE;
    g_assert_null(mc_xrandr_snapshot_new((Display *)(guintptr)1U, 99U,
                                         &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_clear_error(&error);
    malformed_mode_timing = FALSE;
    dangling_monitor_output = TRUE;
    g_assert_null(mc_xrandr_snapshot_new((Display *)(guintptr)1U, 99U,
                                         &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED);
    g_clear_error(&error);
    dangling_monitor_output = FALSE;
    invalid_transform = TRUE;
    g_assert_null(mc_xrandr_snapshot_new((Display *)(guintptr)1U, 99U,
                                         &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_clear_error(&error);
    invalid_transform = FALSE;
}

static void test_parse_global_xft_dpi(void)
{
    gdouble dpi = 0.0;
    const gchar valid[] = "Xft.dpi:\t144.5\n";
    g_assert_true(mc_xrandr_parse_global_xft_dpi(valid, sizeof(valid) - 1U,
                                                 &dpi));
    g_assert_cmpfloat_with_epsilon(dpi, 144.5, 0.001);
    const gchar missing[] = "Xft.antialias: true\n";
    g_assert_false(mc_xrandr_parse_global_xft_dpi(missing,
        sizeof(missing) - 1U, &dpi));
    const gchar malformed[] = "Xft.dpi: 96dpi\n";
    g_assert_false(mc_xrandr_parse_global_xft_dpi(malformed,
        sizeof(malformed) - 1U, &dpi));
    const gchar nan_value[] = "Xft.dpi: nan\n";
    g_assert_false(mc_xrandr_parse_global_xft_dpi(nan_value,
        sizeof(nan_value) - 1U, &dpi));
    gchar *oversized = g_malloc0(1024U * 1024U + 1U);
    memset(oversized, ' ', 1024U * 1024U);
    g_assert_false(mc_xrandr_parse_global_xft_dpi(oversized,
        1024U * 1024U + 1U, &dpi));
    g_free(oversized);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/xrandr/randr15-snapshot", test_randr15_snapshot);
    g_test_add_func("/xrandr/nonidentity-transform", test_nonidentity_output_transform_is_reported);
    g_test_add_func("/xrandr/pre15-crtc-fallback", test_pre_15_crtc_fallback);
    g_test_add_func("/xrandr/randr12-resource-query", test_randr12_uses_legacy_screen_resources);
    g_test_add_func("/xrandr/unrotated-zero-mask", test_unrotated_zero_mask);
    g_test_add_func("/xrandr/unavailable-bounds", test_unavailable_extension_and_oversize);
    g_test_add_func("/xrandr/malformed-data", test_reject_malformed_snapshot_data);
    g_test_add_func("/xrandr/global-xft-dpi", test_parse_global_xft_dpi);
    return g_test_run();
}
