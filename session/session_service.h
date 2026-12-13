#ifndef MACCONTROLD_SESSION_SERVICE_H
#define MACCONTROLD_SESSION_SERVICE_H

#include <gio/gio.h>

typedef struct _McSessionService McSessionService;

#define MC_SESSION_TOPOLOGY_MAX_AGE_US (1000000LL)

McSessionService *mc_session_service_new(GDBusConnection *connection,
    const gchar *session_id, uid_t session_uid, GError **error);
const gchar *mc_session_service_get_bus_name(const McSessionService *service);
gboolean mc_session_service_publish_topology(McSessionService *service,
    GVariant *topology, gint64 observed_monotonic_us, GError **error);
void mc_session_service_free(McSessionService *service);

#endif
