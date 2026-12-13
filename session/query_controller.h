#ifndef MACCONTROLD_SESSION_QUERY_CONTROLLER_H
#define MACCONTROLD_SESSION_QUERY_CONTROLLER_H

#include <glib.h>

typedef struct _McSessionQueryController McSessionQueryController;
typedef void (*McSessionQueryStartFunc)(guint64 generation,
                                        gpointer user_data);
typedef void (*McSessionQueryTimeoutFunc)(guint64 generation,
                                          gpointer user_data);

McSessionQueryController *mc_session_query_controller_new(
    GMainContext *context, guint coalesce_ms, guint timeout_ms,
    McSessionQueryStartFunc start, McSessionQueryTimeoutFunc timeout,
    gpointer user_data, GDestroyNotify destroy);
void mc_session_query_controller_invalidate(
    McSessionQueryController *controller);
gboolean mc_session_query_controller_complete(
    McSessionQueryController *controller, guint64 generation);
gboolean mc_session_query_controller_is_in_flight(
    const McSessionQueryController *controller);
void mc_session_query_controller_free(McSessionQueryController *controller);

#endif
