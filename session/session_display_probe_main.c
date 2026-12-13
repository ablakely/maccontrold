#include "session_display_probe.h"
#include "session_probe.h"
#include "xsettings.h"

#include <unistd.h>

int main(void)
{
    GError *error = NULL;
    Display *display = XOpenDisplay(NULL);
    if (!display) {
        g_printerr("maccontrold-session-display-probe: unable to connect to the session display\n");
        return 2;
    }
    GVariant *result = mc_session_display_probe_snapshot(display,
        DefaultRootWindow(display), &error);
    if (result) {
        McXsettingsObservations xsettings = {0};
        if (mc_xsettings_read(display, DefaultScreen(display), &xsettings)) {
            GVariantDict dictionary;
            g_variant_dict_init(&dictionary, result);
            if (xsettings.gtk_window_scale_available)
                g_variant_dict_insert(&dictionary,
                    "gtk-window-scaling-factor", "u",
                    xsettings.gtk_window_scale);
            if (xsettings.xft_dpi_available)
                g_variant_dict_insert(&dictionary, "xsettings-xft-dpi", "d",
                                      xsettings.xft_dpi);
            g_variant_unref(result);
            result = g_variant_ref_sink(g_variant_dict_end(&dictionary));
        }
    }
    XCloseDisplay(display);
    if (!result) {
        g_printerr("maccontrold-session-display-probe: %s\n",
                   error ? error->message : "display snapshot failed");
        g_clear_error(&error);
        return 3;
    }
    gboolean ok = mc_session_probe_write_result(result, STDOUT_FILENO, &error);
    g_variant_unref(result);
    if (!ok)
        g_printerr("maccontrold-session-display-probe: %s\n",
                   error ? error->message : "unable to write snapshot");
    g_clear_error(&error);
    return ok ? 0 : 4;
}
