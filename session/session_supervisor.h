#ifndef MACCONTROLD_SESSION_SUPERVISOR_H
#define MACCONTROLD_SESSION_SUPERVISOR_H

#include "session_service.h"

#include <sys/types.h>

typedef struct _McSessionSupervisor McSessionSupervisor;
typedef void (*McSessionSupervisorStateFunc)(gboolean online,
    McSessionService *service, const gchar *detail, gpointer user_data);

/* Starts asynchronously using DBUS_SESSION_BUS_ADDRESS and keeps one
 * per-session service registered while the user bus is available. */
McSessionSupervisor *mc_session_supervisor_new(const gchar *session_id,
    uid_t session_uid, guint retry_min_ms, guint retry_max_ms,
    McSessionSupervisorStateFunc state_changed, gpointer user_data,
    GDestroyNotify destroy, GError **error);
gboolean mc_session_supervisor_is_online(
    const McSessionSupervisor *supervisor);
void mc_session_supervisor_free(McSessionSupervisor *supervisor);

#endif
