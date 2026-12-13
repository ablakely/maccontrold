#include "session_identity.h"

#include <string.h>

#define SESSION_BUS_PREFIX "org.maccontrol.Maccontrold.Session.S_"

static gboolean valid_session_id(const gchar *session_id)
{
    if (!session_id || !session_id[0]) return FALSE;
    gsize length = strlen(session_id);
    if (length > MC_SESSION_ID_MAX_BYTES ||
        !g_utf8_validate(session_id, (gssize)length, NULL))
        return FALSE;
    for (const gchar *cursor = session_id; *cursor;) {
        gunichar character = g_utf8_get_char(cursor);
        if (g_unichar_iscntrl(character)) return FALSE;
        cursor = g_utf8_next_char(cursor);
    }
    return TRUE;
}

gchar *mc_session_bus_name(const gchar *session_id, GError **error)
{
    static const gchar hex[] = "0123456789abcdef";
    if (!valid_session_id(session_id)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Session ID is missing, malformed, or overlong");
        return NULL;
    }
    gsize prefix_length = sizeof(SESSION_BUS_PREFIX) - 1U;
    gsize input_length = strlen(session_id);
    gchar *bus_name = g_try_malloc0(prefix_length + input_length * 2U + 1U);
    if (!bus_name) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate session bus name");
        return NULL;
    }
    memcpy(bus_name, SESSION_BUS_PREFIX, prefix_length);
    for (gsize i = 0; i < input_length; i++) {
        guint8 byte = (guint8)session_id[i];
        bus_name[prefix_length + i * 2U] = hex[byte >> 4];
        bus_name[prefix_length + i * 2U + 1U] = hex[byte & 0x0fU];
    }
    if (!g_dbus_is_name(bus_name)) {
        g_free(bus_name);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Encoded session bus name is invalid");
        return NULL;
    }
    return bus_name;
}

static gint hex_value(gchar value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

gchar *mc_session_id_from_bus_name(const gchar *bus_name, GError **error)
{
    gsize prefix_length = sizeof(SESSION_BUS_PREFIX) - 1U;
    if (!bus_name || !g_str_has_prefix(bus_name, SESSION_BUS_PREFIX) ||
        !g_dbus_is_name(bus_name)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Bus name is not a MacControl session name");
        return NULL;
    }
    const gchar *hex = bus_name + prefix_length;
    gsize hex_length = strlen(hex);
    if (hex_length == 0U || (hex_length & 1U) != 0U ||
        hex_length / 2U > MC_SESSION_ID_MAX_BYTES) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Encoded session ID has invalid length");
        return NULL;
    }
    gsize output_length = hex_length / 2U;
    gchar *session_id = g_try_malloc(output_length + 1U);
    if (!session_id) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate decoded session ID");
        return NULL;
    }
    for (gsize i = 0; i < output_length; i++) {
        gint high = hex_value(hex[i * 2U]);
        gint low = hex_value(hex[i * 2U + 1U]);
        if (high < 0 || low < 0) {
            g_free(session_id);
            g_set_error_literal(error, G_IO_ERROR,
                G_IO_ERROR_INVALID_ARGUMENT,
                "Encoded session ID contains invalid hexadecimal data");
            return NULL;
        }
        session_id[i] = (gchar)((high << 4) | low);
        if (session_id[i] == '\0') {
            g_free(session_id);
            g_set_error_literal(error, G_IO_ERROR,
                G_IO_ERROR_INVALID_ARGUMENT,
                "Encoded session ID contains a NUL byte");
            return NULL;
        }
    }
    session_id[output_length] = '\0';
    if (strlen(session_id) != output_length ||
        !valid_session_id(session_id)) {
        g_free(session_id);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Decoded session ID is malformed");
        return NULL;
    }
    return session_id;
}
