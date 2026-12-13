#include "session_display_probe.h"
#include "topology_variant.h"
#include "xrandr_snapshot.h"

GVariant *mc_session_display_probe_snapshot(Display *display, Window root,
                                             GError **error)
{
    McXrandrSnapshot *snapshot = mc_xrandr_snapshot_new(display, root, error);
    if (!snapshot) return NULL;
    GVariant *result = mc_topology_to_variant(
        mc_xrandr_snapshot_get_topology(snapshot), error);
    gdouble global_xft_dpi = 0.0;
    if (result && mc_xrandr_snapshot_get_global_xft_dpi(snapshot,
                                                       &global_xft_dpi)) {
        GVariantDict dictionary;
        g_variant_dict_init(&dictionary, result);
        g_variant_dict_insert(&dictionary, "global-xft-dpi", "d",
                              global_xft_dpi);
        g_variant_unref(result);
        result = g_variant_ref_sink(g_variant_dict_end(&dictionary));
    }
    mc_xrandr_snapshot_free(snapshot);
    return result;
}
