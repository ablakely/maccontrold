#ifndef MACCONTROLD_SESSION_RANDR_EVENTS_H
#define MACCONTROLD_SESSION_RANDR_EVENTS_H

#include <glib.h>
#include <xcb/randr.h>

typedef struct _McSessionRandrEvents McSessionRandrEvents;
typedef void (*McSessionRandrChangedFunc)(gpointer user_data);

McSessionRandrEvents *mc_session_randr_events_new(const gchar *display_name,
    GMainContext *context, McSessionRandrChangedFunc changed,
    gpointer user_data, GDestroyNotify destroy, GError **error);
void mc_session_randr_events_free(McSessionRandrEvents *events);
gboolean mc_session_randr_events_is_connected(
    const McSessionRandrEvents *events);

/* The helper is kept public to permit event-mask qualification without an X
 * server. Unknown event types are ignored. */
gboolean mc_session_randr_event_is_change(guint8 response_type,
                                          guint8 first_event);

#endif
