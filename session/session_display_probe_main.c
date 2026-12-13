#include "session_display_probe.h"
#include "session_probe.h"

#include <unistd.h>

int main(void)
{
    GError *error = NULL;
    Display *display = XOpenDisplay(NULL);
    if (!display) return 2;
    GVariant *result = mc_session_display_probe_snapshot(display,
        DefaultRootWindow(display), &error);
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
