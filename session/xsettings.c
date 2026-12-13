#include "xsettings.h"

#include <X11/Xatom.h>
#include <math.h>
#include <string.h>

static gint trapped_x_error;

static int trap_x_error(Display *display, XErrorEvent *event)
{
    (void)display;
    trapped_x_error = event->error_code;
    return 0;
}

static gboolean take(gsize *offset, gsize amount, gsize length)
{
    if (*offset > length || amount > length - *offset) return FALSE;
    *offset += amount;
    return TRUE;
}

static gboolean read_u16(const guint8 *data, gsize length, gsize *offset,
                         gboolean little_endian, guint16 *value)
{
    if (!take(offset, 2U, length)) return FALSE;
    const guint8 *p = data + *offset - 2U;
    *value = little_endian ? (guint16)((guint16)p[0] | ((guint16)p[1] << 8))
                           : (guint16)(((guint16)p[0] << 8) | p[1]);
    return TRUE;
}

static gboolean read_u32(const guint8 *data, gsize length, gsize *offset,
                         gboolean little_endian, guint32 *value)
{
    if (!take(offset, 4U, length)) return FALSE;
    const guint8 *p = data + *offset - 4U;
    if (little_endian)
        *value = (guint32)p[0] | ((guint32)p[1] << 8) |
                 ((guint32)p[2] << 16) | ((guint32)p[3] << 24);
    else
        *value = ((guint32)p[0] << 24) | ((guint32)p[1] << 16) |
                 ((guint32)p[2] << 8) | (guint32)p[3];
    return TRUE;
}

static gboolean valid_name(const guint8 *name, guint16 length)
{
    if (!length) return FALSE;
    gboolean component_start = TRUE;
    for (guint16 i = 0; i < length; i++) {
        guint8 c = name[i];
        if (c == '/') {
            if (component_start || i + 1U == length) return FALSE;
            component_start = TRUE;
        } else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                   c == '_') {
            component_start = FALSE;
        } else if (c >= '0' && c <= '9') {
            if (component_start) return FALSE;
            component_start = FALSE;
        } else {
            return FALSE;
        }
    }
    return TRUE;
}

gboolean mc_xsettings_parse(const guint8 *data, gsize length,
                            McXsettingsObservations *observations)
{
    if (!data || !observations || length < 12U ||
        length > MC_XSETTINGS_MAX_BYTES || (data[0] != 0U && data[0] != 1U))
        return FALSE;

    McXsettingsObservations result = {0};
    gboolean little_endian = data[0] == 0U;
    gboolean saw_scale = FALSE, saw_xft_dpi = FALSE;
    gsize offset = 4U;
    guint32 serial = 0, count = 0;
    if (!read_u32(data, length, &offset, little_endian, &serial) ||
        !read_u32(data, length, &offset, little_endian, &count) ||
        count > MC_XSETTINGS_MAX_RECORDS)
        return FALSE;
    (void)serial;

    for (guint32 i = 0; i < count; i++) {
        if (!take(&offset, 1U, length)) return FALSE;
        guint8 type = data[offset - 1U];
        if (!take(&offset, 1U, length)) return FALSE;
        guint16 name_length = 0;
        if (!read_u16(data, length, &offset, little_endian, &name_length) ||
            !name_length || name_length > 256U ||
            name_length > length - offset)
            return FALSE;
        const guint8 *name = data + offset;
        if (!valid_name(name, name_length)) return FALSE;
        if (!take(&offset, name_length, length)) return FALSE;
        gsize padding = (4U - (name_length & 3U)) & 3U;
        if (!take(&offset, padding, length) ||
            !take(&offset, 4U, length)) /* last-change-serial */
            return FALSE;

        gboolean is_scale = name_length == strlen("Gdk/WindowScalingFactor") &&
            memcmp(name, "Gdk/WindowScalingFactor", name_length) == 0;
        gboolean is_xft_dpi = name_length == strlen("Xft/DPI") &&
            memcmp(name, "Xft/DPI", name_length) == 0;
        if ((is_scale && saw_scale) || (is_xft_dpi && saw_xft_dpi))
            return FALSE;

        if (type == 0U) {
            guint32 raw = 0;
            if (!read_u32(data, length, &offset, little_endian, &raw))
                return FALSE;
            gint32 value;
            memcpy(&value, &raw, sizeof(value));
            if (is_scale) {
                if (value < 1 || value > 8) return FALSE;
                saw_scale = TRUE;
                result.gtk_window_scale = (guint)value;
                result.gtk_window_scale_available = TRUE;
            } else if (is_xft_dpi) {
                saw_xft_dpi = TRUE;
                if (value != -1) {
                    gdouble dpi = (gdouble)value / 1024.0;
                    if (!isfinite(dpi) || dpi < 20.0 || dpi > 1000.0)
                        return FALSE;
                    result.xft_dpi = dpi;
                    result.xft_dpi_available = TRUE;
                }
            }
        } else if (type == 1U) {
            guint32 string_length = 0;
            if (!read_u32(data, length, &offset, little_endian,
                          &string_length) || string_length > length - offset ||
                !take(&offset, string_length, length))
                return FALSE;
            padding = (4U - (string_length & 3U)) & 3U;
            if (!take(&offset, padding, length)) return FALSE;
        } else if (type == 2U) {
            if (!take(&offset, 8U, length)) return FALSE;
        } else {
            return FALSE;
        }
    }
    if (offset != length) return FALSE;
    *observations = result;
    return TRUE;
}

gboolean mc_xsettings_read(Display *display, gint screen,
                           McXsettingsObservations *observations)
{
    if (!display || !observations || screen < 0 ||
        screen >= ScreenCount(display))
        return FALSE;
    gchar selection_name[32];
    g_snprintf(selection_name, sizeof(selection_name), "_XSETTINGS_S%d", screen);
    Atom selection = XInternAtom(display, selection_name, True);
    Atom property = XInternAtom(display, "_XSETTINGS_SETTINGS", True);
    if (selection == None || property == None) return FALSE;

    XSync(display, False);
    XErrorHandler previous_handler = XSetErrorHandler(trap_x_error);
    trapped_x_error = 0;
    XGrabServer(display);
    Window owner = XGetSelectionOwner(display, selection);
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long item_count = 0, bytes_after = 0;
    unsigned char *contents = NULL;
    int status = BadWindow;
    if (owner != None) {
        status = XGetWindowProperty(display, owner, property, 0,
            (long)((MC_XSETTINGS_MAX_BYTES + 3U) / 4U), False,
            AnyPropertyType, &actual_type, &actual_format, &item_count,
            &bytes_after, &contents);
    }
    XUngrabServer(display);
    XSync(display, False);
    XSetErrorHandler(previous_handler);

    gboolean valid = !trapped_x_error && owner != None && status == Success &&
        actual_type == property && actual_format == 8 && bytes_after == 0 &&
        item_count <= MC_XSETTINGS_MAX_BYTES && contents != NULL;
    McXsettingsObservations parsed = {0};
    if (valid)
        valid = mc_xsettings_parse(contents, (gsize)item_count, &parsed);
    if (contents) XFree(contents);
    if (valid) *observations = parsed;
    return valid;
}
