#include "xsettings.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <glib.h>
#include <math.h>
#include <string.h>

#ifndef MC_XSETTINGS_PROBE_PATH
#error "MC_XSETTINGS_PROBE_PATH is required"
#endif

static void append_u16(GByteArray *bytes, guint16 value)
{
    guint8 encoded[] = {(guint8)value, (guint8)(value >> 8)};
    g_byte_array_append(bytes, encoded, sizeof(encoded));
}

static void append_u32(GByteArray *bytes, guint32 value)
{
    guint8 encoded[] = {(guint8)value, (guint8)(value >> 8),
                        (guint8)(value >> 16), (guint8)(value >> 24)};
    g_byte_array_append(bytes, encoded, sizeof(encoded));
}

static void append_integer(GByteArray *bytes, const gchar *name, gint32 value)
{
    gsize name_length = strlen(name);
    guint8 header[] = {0, 0};
    g_byte_array_append(bytes, header, sizeof(header));
    append_u16(bytes, (guint16)name_length);
    g_byte_array_append(bytes, (const guint8 *)name, (guint)name_length);
    while (bytes->len & 3U) {
        guint8 zero = 0;
        g_byte_array_append(bytes, &zero, 1);
    }
    append_u32(bytes, 1U);
    append_u32(bytes, (guint32)value);
}

static gboolean verify_probe_result(gboolean expect_settings, GError **error)
{
    GSubprocess *process = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE |
        G_SUBPROCESS_FLAGS_STDERR_PIPE, error, MC_XSETTINGS_PROBE_PATH, NULL);
    if (!process) return FALSE;
    GBytes *stdout_bytes = NULL, *stderr_bytes = NULL;
    gboolean ok = g_subprocess_communicate(process, NULL, NULL, &stdout_bytes,
                                            &stderr_bytes, error);
    if (ok && !g_subprocess_get_successful(process)) {
        gsize size = 0;
        const gchar *stderr_text = g_bytes_get_data(stderr_bytes, &size);
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                    "Display probe failed: %.*s", (int)MIN(size, 512U),
                    stderr_text ? stderr_text : "(no diagnostic)");
        ok = FALSE;
    }
    if (ok) {
        gsize size = 0;
        const guint8 *data = g_bytes_get_data(stdout_bytes, &size);
        guint32 frame_le = 0;
        if (size >= 4U) memcpy(&frame_le, data, sizeof(frame_le));
        guint32 frame = GUINT32_FROM_LE(frame_le);
        if (size < 4U || frame != size - 4U) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Probe returned an invalid frame");
            ok = FALSE;
        } else {
            GBytes *payload = g_bytes_new_from_bytes(stdout_bytes, 4U, frame);
            GVariant *result = g_variant_new_from_bytes(
                G_VARIANT_TYPE("a{sv}"), payload, FALSE);
            g_bytes_unref(payload);
            guint scale = 0;
            gdouble dpi = 0.0;
            gboolean has_scale = g_variant_lookup(result,
                "gtk-window-scaling-factor", "u", &scale);
            gboolean has_dpi = g_variant_lookup(result, "xsettings-xft-dpi",
                                                "d", &dpi);
            ok = g_variant_is_normal_form(result) &&
                (expect_settings
                    ? has_scale && has_dpi && scale == 2U &&
                      fabs(dpi - 136.0) < 0.001
                    : !has_scale && !has_dpi);
            if (!ok)
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                    "Probe returned unexpected synthetic XSETTINGS values");
            g_variant_unref(result);
        }
    }
    g_clear_pointer(&stdout_bytes, g_bytes_unref);
    g_clear_pointer(&stderr_bytes, g_bytes_unref);
    g_object_unref(process);
    return ok;
}

int main(void)
{
    Display *display = XOpenDisplay(NULL);
    if (!display) {
        g_printerr("unable to open test X display\n");
        return 2;
    }
    gint screen = DefaultScreen(display);
    gchar selection_name[32];
    g_snprintf(selection_name, sizeof(selection_name), "_XSETTINGS_S%d",
               screen);
    Atom selection = XInternAtom(display, selection_name, False);
    Atom property = XInternAtom(display, "_XSETTINGS_SETTINGS", False);
    Window owner = XCreateSimpleWindow(display, RootWindow(display, screen),
        0, 0, 1, 1, 0, 0, 0);
    GByteArray *settings = g_byte_array_new();
    guint8 header[] = {0, 0, 0, 0};
    g_byte_array_append(settings, header, sizeof(header));
    append_u32(settings, 1U);
    append_u32(settings, 2U);
    append_integer(settings, "Gdk/WindowScalingFactor", 2);
    append_integer(settings, "Xft/DPI", 139264);
    XChangeProperty(display, owner, property, property, 8, PropModeReplace,
                    settings->data, (int)settings->len);
    XSetSelectionOwner(display, selection, owner, CurrentTime);
    XSync(display, False);

    GError *error = NULL;
    gboolean ok = verify_probe_result(TRUE, &error);
    if (!ok) {
        g_printerr("%s\n", error ? error->message : "probe verification failed");
        g_clear_error(&error);
    }
    XSetSelectionOwner(display, selection, None, CurrentTime);
    XSync(display, False);
    ok = ok && verify_probe_result(FALSE, &error);
    if (!ok && error) {
        g_printerr("%s\n", error->message);
        g_clear_error(&error);
    }

    XSetSelectionOwner(display, selection, owner, CurrentTime);
    guint8 malformed[] = {0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    XChangeProperty(display, owner, property, property, 8, PropModeReplace,
                    malformed, sizeof(malformed));
    XSync(display, False);
    ok = ok && verify_probe_result(FALSE, &error);
    if (!ok && error) {
        g_printerr("%s\n", error->message);
        g_clear_error(&error);
    }

    XSetSelectionOwner(display, selection, None, CurrentTime);
    XDestroyWindow(display, owner);
    XSync(display, False);
    g_byte_array_unref(settings);
    XCloseDisplay(display);
    return ok ? 0 : 1;
}
