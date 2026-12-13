#include "session_identity_policy.h"

#include "session_identity.h"

#include <string.h>

gboolean mc_session_identity_policy_validate(const gchar *logind_session_id,
    const gchar *inherited_session_id, uid_t logind_uid, uid_t process_uid,
    uid_t process_euid, gboolean active, const gchar *session_type,
    const gchar *display, GError **error)
{
    GError *identity_error = NULL;
    gchar *encoded_name = mc_session_bus_name(logind_session_id,
                                              &identity_error);
    g_free(encoded_name);
    if (identity_error) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
                            "Logind returned an invalid session identity");
        g_clear_error(&identity_error);
        return FALSE;
    }
    gboolean supported_type = session_type &&
        (g_str_equal(session_type, "x11") ||
         g_str_equal(session_type, "tty"));
    if (!inherited_session_id ||
        !g_str_equal(logind_session_id, inherited_session_id) ||
        logind_uid != process_uid || logind_uid != process_euid ||
        process_euid == 0U || !active || !supported_type ||
        !display || !display[0] || strlen(display) > 512U ||
        !g_utf8_validate(display, -1, NULL)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
            "Process does not belong to an active supported X11 session");
        return FALSE;
    }
    return TRUE;
}
