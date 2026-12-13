#ifndef MACCONTROLD_SESSION_WORKER_H
#define MACCONTROLD_SESSION_WORKER_H

#include <gio/gio.h>

typedef struct _McSessionWorker McSessionWorker;
typedef GVariant *(*McSessionWorkerQueryFunc)(GCancellable *cancellable,
                                               gpointer user_data,
                                               GError **error);
typedef void (*McSessionWorkerCompleteFunc)(guint64 generation,
    GVariant *result, const GError *error, gpointer user_data);

McSessionWorker *mc_session_worker_new(McSessionWorkerQueryFunc query,
    McSessionWorkerCompleteFunc complete, gpointer user_data,
    GDestroyNotify destroy);
gboolean mc_session_worker_start(McSessionWorker *worker,
                                  guint64 generation);
void mc_session_worker_cancel(McSessionWorker *worker);
gboolean mc_session_worker_is_in_flight(const McSessionWorker *worker);
void mc_session_worker_free(McSessionWorker *worker);

#endif
