#ifndef MACCONTROLD_SESSION_DISPLAY_PIPELINE_H
#define MACCONTROLD_SESSION_DISPLAY_PIPELINE_H

#include "query_controller.h"
#include "session_service.h"
#include "session_worker.h"

typedef struct _McSessionDisplayPipeline McSessionDisplayPipeline;
typedef void (*McSessionDisplayPublishedFunc)(guint64 generation,
    gboolean published, const gchar *detail, gpointer user_data);

/* provider_data is consumed only on success and remains alive until a
 * cancelled in-flight worker has drained after pipeline teardown. */
McSessionDisplayPipeline *mc_session_display_pipeline_new(
    GMainContext *context, McSessionService *service,
    McSessionWorkerQueryFunc query, gpointer provider_data,
    GDestroyNotify provider_destroy,
    McSessionDisplayPublishedFunc published, gpointer user_data,
    GDestroyNotify destroy, GError **error);
void mc_session_display_pipeline_set_service(
    McSessionDisplayPipeline *pipeline, McSessionService *service);
void mc_session_display_pipeline_invalidate(
    McSessionDisplayPipeline *pipeline);
void mc_session_display_pipeline_free(McSessionDisplayPipeline *pipeline);

#endif
