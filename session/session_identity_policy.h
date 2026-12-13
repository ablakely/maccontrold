#ifndef MACCONTROLD_SESSION_IDENTITY_POLICY_H
#define MACCONTROLD_SESSION_IDENTITY_POLICY_H

#include <gio/gio.h>
#include <sys/types.h>

gboolean mc_session_identity_policy_validate(const gchar *logind_session_id,
    const gchar *inherited_session_id, uid_t logind_uid, uid_t process_uid,
    uid_t process_euid, gboolean active, const gchar *session_type,
    const gchar *display, GError **error);

#endif
