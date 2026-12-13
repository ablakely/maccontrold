#include "topology_variant.h"
#include "xrandr_snapshot.h"
#include "session_probe.h"

#include <X11/Xlib.h>
#include <unistd.h>

int main(void)
{
    GError *error = NULL;
    Display *display = XOpenDisplay(NULL);
    if (!display) return 2;
    Window root = DefaultRootWindow(display);
    McXrandrSnapshot *snapshot = mc_xrandr_snapshot_new(display, root, &error);
    GVariant *result = snapshot
        ? mc_topology_to_variant(mc_xrandr_snapshot_get_topology(snapshot),
                                 &error)
        : NULL;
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
    XCloseDisplay(display);
    if (!result) {
        g_clear_error(&error);
        return 3;
    }
    gboolean ok = mc_session_probe_write_result(result, STDOUT_FILENO, &error);
    g_variant_unref(result);
    g_clear_error(&error);
    return ok ? 0 : 4;
}
