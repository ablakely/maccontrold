#ifndef MACCONTROLD_SESSION_IDENTITY_H
#define MACCONTROLD_SESSION_IDENTITY_H

#include <gio/gio.h>

#define MC_SESSION_ID_MAX_BYTES 64U

gchar *mc_session_bus_name(const gchar *session_id, GError **error);
gchar *mc_session_id_from_bus_name(const gchar *bus_name, GError **error);

#endif
