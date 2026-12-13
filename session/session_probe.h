#ifndef MACCONTROLD_SESSION_PROBE_H
#define MACCONTROLD_SESSION_PROBE_H

#include <gio/gio.h>

typedef struct _McSessionProbe McSessionProbe;

/* Arguments are fixed by the trusted session backend, never supplied by a
 * D-Bus client. The target must be an absolute executable path. */
McSessionProbe *mc_session_probe_new(const gchar *executable,
    const gchar *const *arguments, GError **error);
GVariant *mc_session_probe_query(GCancellable *cancellable,
    gpointer user_data, GError **error);
void mc_session_probe_free(gpointer probe);

/* Used only by the isolated probe executable. Writes a bounded, length-framed
 * normal-form a{sv} value to stdout. */
gboolean mc_session_probe_write_result(GVariant *result, gint fd,
                                       GError **error);

#endif
