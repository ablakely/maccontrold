#ifndef MACCONTROLD_SESSION_REFRESH_COALESCER_H
#define MACCONTROLD_SESSION_REFRESH_COALESCER_H

#include <glib.h>

typedef struct _McSessionRefreshCoalescer McSessionRefreshCoalescer;
typedef void (*McSessionRefreshFunc)(gpointer user_data);

McSessionRefreshCoalescer *mc_session_refresh_coalescer_new(
    GMainContext *context, guint delay_ms, McSessionRefreshFunc callback,
    gpointer user_data, GDestroyNotify destroy);
void mc_session_refresh_coalescer_queue(McSessionRefreshCoalescer *coalescer);
void mc_session_refresh_coalescer_cancel(McSessionRefreshCoalescer *coalescer);
void mc_session_refresh_coalescer_free(McSessionRefreshCoalescer *coalescer);

#endif
