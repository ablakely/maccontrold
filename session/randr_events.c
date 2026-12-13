#include "randr_events.h"

#include <gio/gio.h>
#include <glib-unix.h>
#include <xcb/xcb.h>
#include <xcb/randr.h>
#include <stdlib.h>
#include <string.h>

#define MC_RANDR_EVENTS_PER_DISPATCH 64U

struct _McSessionRandrEvents {
    xcb_connection_t *connection;
    GMainContext *context;
    GSource *source;
    GSource *dispatch_source;
    guint8 first_event;
    McSessionRandrChangedFunc changed;
    gpointer user_data;
    GDestroyNotify destroy;
    gboolean connected;
};

gboolean mc_session_randr_event_is_change(guint8 response_type,
                                          guint8 first_event)
{
    guint8 event_type = response_type & 0x7fU;
    return event_type == first_event || event_type == first_event + 1U;
}

static gboolean dispatch_events(McSessionRandrEvents *events)
{
    gboolean changed = FALSE;
    xcb_generic_event_t *event = NULL;
    guint dispatched = 0;
    while (dispatched < MC_RANDR_EVENTS_PER_DISPATCH &&
           (event = xcb_poll_for_event(events->connection)) != NULL) {
        dispatched++;
        if (mc_session_randr_event_is_change(event->response_type,
                                             events->first_event))
            changed = TRUE;
        free(event);
    }
    if (changed) events->changed(events->user_data);
    return dispatched == MC_RANDR_EVENTS_PER_DISPATCH;
}

static gboolean dispatch_idle(gpointer data)
{
    McSessionRandrEvents *events = data;
    gboolean more = dispatch_events(events);
    if (xcb_connection_has_error(events->connection)) {
        events->connected = FALSE;
        more = FALSE;
    }
    if (!more) {
        GSource *source = events->dispatch_source;
        events->dispatch_source = NULL;
        g_source_unref(source);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static gboolean event_source_ready(gint fd, GIOCondition condition,
                                   gpointer data)
{
    McSessionRandrEvents *events = data;
    if (condition & (G_IO_ERR | G_IO_HUP | G_IO_NVAL)) {
        events->connected = FALSE;
        return G_SOURCE_REMOVE;
    }
    gboolean more = dispatch_events(events);
    if (xcb_connection_has_error(events->connection)) {
        events->connected = FALSE;
        return G_SOURCE_REMOVE;
    }
    if (more && !events->dispatch_source) {
        events->dispatch_source = g_idle_source_new();
        if (!events->dispatch_source) return G_SOURCE_REMOVE;
        g_source_set_callback(events->dispatch_source, dispatch_idle, events,
                              NULL);
        if (g_source_attach(events->dispatch_source, events->context) == 0U) {
            g_source_unref(events->dispatch_source);
            events->dispatch_source = NULL;
            return G_SOURCE_REMOVE;
        }
    }
    (void)fd;
    return G_SOURCE_CONTINUE;
}

McSessionRandrEvents *mc_session_randr_events_new(const gchar *display_name,
    GMainContext *context, McSessionRandrChangedFunc changed,
    gpointer user_data, GDestroyNotify destroy, GError **error)
{
    if (!changed || (display_name && strlen(display_name) > 4096U)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Invalid RandR event source arguments");
        return NULL;
    }
    int screen_number = 0;
    xcb_connection_t *connection = xcb_connect(display_name, &screen_number);
    if (!connection || xcb_connection_has_error(connection)) {
        if (connection) xcb_disconnect(connection);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_CONNECTED,
                            "Unable to connect the RandR event source");
        return NULL;
    }
    const xcb_query_extension_reply_t *extension =
        xcb_get_extension_data(connection, &xcb_randr_id);
    if (!extension || !extension->present) {
        xcb_disconnect(connection);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "X server does not provide RandR events");
        return NULL;
    }
    xcb_screen_iterator_t screens = xcb_setup_roots_iterator(
        xcb_get_setup(connection));
    for (int i = 0; i < screen_number && screens.rem; i++)
        xcb_screen_next(&screens);
    if (!screens.rem) {
        xcb_disconnect(connection);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "X server returned no selected screen");
        return NULL;
    }
    xcb_randr_query_version_cookie_t version_cookie =
        xcb_randr_query_version(connection, 1U, 2U);
    xcb_generic_error_t *protocol_error = NULL;
    xcb_randr_query_version_reply_t *version =
        xcb_randr_query_version_reply(connection, version_cookie,
                                      &protocol_error);
    free(protocol_error);
    if (!version) {
        xcb_disconnect(connection);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "Unable to negotiate RandR event version");
        return NULL;
    }
    free(version);
    uint16_t mask = XCB_RANDR_NOTIFY_MASK_SCREEN_CHANGE |
        XCB_RANDR_NOTIFY_MASK_CRTC_CHANGE |
        XCB_RANDR_NOTIFY_MASK_OUTPUT_CHANGE |
        XCB_RANDR_NOTIFY_MASK_OUTPUT_PROPERTY |
        XCB_RANDR_NOTIFY_MASK_RESOURCE_CHANGE;
    xcb_void_cookie_t select_cookie = xcb_randr_select_input_checked(
        connection, screens.data->root, mask);
    xcb_generic_error_t *select_error = xcb_request_check(connection,
                                                           select_cookie);
    if (select_error || xcb_connection_has_error(connection)) {
        free(select_error);
        xcb_disconnect(connection);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "Unable to subscribe to RandR changes");
        return NULL;
    }
    free(select_error);
    McSessionRandrEvents *events = g_try_new0(McSessionRandrEvents, 1);
    if (!events) {
        xcb_disconnect(connection);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate RandR event source");
        return NULL;
    }
    events->connection = connection;
    events->context = g_main_context_ref(context ? context
                                                 : g_main_context_default());
    events->first_event = extension->first_event;
    events->changed = changed;
    events->user_data = user_data;
    events->destroy = destroy;
    events->source = g_unix_fd_source_new(xcb_get_file_descriptor(connection),
                                          G_IO_IN | G_IO_ERR | G_IO_HUP);
    /* Keep event storms from outranking the session service's normal work. */
    g_source_set_priority(events->source, G_PRIORITY_DEFAULT_IDLE);
    g_source_set_callback(events->source, G_SOURCE_FUNC(event_source_ready),
                          events, NULL);
    if (g_source_attach(events->source, events->context) == 0U) {
        g_source_destroy(events->source);
        g_source_unref(events->source);
        g_main_context_unref(events->context);
        xcb_disconnect(connection);
        g_free(events);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "Unable to attach RandR event source");
        return NULL;
    }
    events->connected = TRUE;
    return events;
}

gboolean mc_session_randr_events_is_connected(
    const McSessionRandrEvents *events)
{
    return events && events->connected;
}

void mc_session_randr_events_free(McSessionRandrEvents *events)
{
    if (!events) return;
    if (events->source) {
        g_source_destroy(events->source);
        g_source_unref(events->source);
    }
    if (events->dispatch_source) {
        g_source_destroy(events->dispatch_source);
        g_source_unref(events->dispatch_source);
    }
    if (events->destroy) events->destroy(events->user_data);
    if (events->connection) xcb_disconnect(events->connection);
    g_main_context_unref(events->context);
    g_free(events);
}
