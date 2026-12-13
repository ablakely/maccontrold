#ifndef MACCONTROLD_POWER_PROFILE_CLIENT_H
#define MACCONTROLD_POWER_PROFILE_CLIENT_H

#include <gio/gio.h>

GVariant *mc_power_profile_set(GDBusConnection *connection,
                               const gchar *requested_profile,
                               GError **error);

#endif
