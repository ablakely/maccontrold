#include "session_display_pipeline.h"
#include "session_identity_policy.h"
#include "session_probe.h"
#include "session_supervisor.h"
#ifdef MC_SESSION_HAVE_RANDR_WATCHER
#include "randr_events.h"
#endif
#include <gio/gio.h>
#include <glib-unix.h>
#include <systemd/sd-login.h>
#include <signal.h>
#include <unistd.h>

typedef struct {
    McSessionDisplayPipeline *pipeline;
    gboolean bus_online;
#ifdef MC_SESSION_HAVE_RANDR_WATCHER
    McSessionRandrEvents *randr_events;
#endif
} SessionApp;

static gboolean stop_loop(gpointer data)
{
    g_main_loop_quit(data);
    return G_SOURCE_CONTINUE;
}

static void bus_state_changed(gboolean online, McSessionService *service,
    const gchar *detail, gpointer data)
{
    SessionApp *app = data;
    app->bus_online = online;
    mc_session_display_pipeline_set_service(app->pipeline,
                                            online ? service : NULL);
    g_message("session bus %s: %s", online ? "online" : "offline", detail);
}

#ifdef MC_SESSION_HAVE_RANDR_WATCHER
static void randr_changed(gpointer data);
#endif

static gboolean refresh_display(gpointer data)
{
    SessionApp *app = data;
#ifdef MC_SESSION_HAVE_RANDR_WATCHER
    if (!mc_session_randr_events_is_connected(app->randr_events)) {
        if (app->randr_events)
            mc_session_randr_events_free(app->randr_events);
        GError *error = NULL;
        app->randr_events = mc_session_randr_events_new(NULL, NULL,
            randr_changed, app, NULL, &error);
        if (!app->randr_events) {
            g_debug("RandR event watcher unavailable: %s",
                    error ? error->message : "unknown error");
            g_clear_error(&error);
        }
    }
#endif
    if (app->bus_online)
        mc_session_display_pipeline_invalidate(app->pipeline);
    return G_SOURCE_CONTINUE;
}

#ifdef MC_SESSION_HAVE_RANDR_WATCHER
static void randr_changed(gpointer data)
{
    SessionApp *app = data;
    if (app->bus_online)
        mc_session_display_pipeline_invalidate(app->pipeline);
}
#endif

static gboolean current_session_identity(gchar **session_id, GError **error)
{
    uid_t session_uid = (uid_t)-1;
    gchar *session_type = NULL;
    int result = sd_pid_get_session(getpid(), session_id);
    if (result < 0) goto fail;
    result = sd_session_get_uid(*session_id, &session_uid);
    if (result < 0) goto fail;
    result = sd_session_get_type(*session_id, &session_type);
    if (result < 0) goto fail;
    int active = sd_session_is_active(*session_id);
    if (active < 0) {
        result = active;
        goto fail;
    }
    const gchar *inherited_session = g_getenv("XDG_SESSION_ID");
    gboolean valid = mc_session_identity_policy_validate(*session_id,
        inherited_session, session_uid, getuid(), geteuid(), active > 0,
        session_type, g_getenv("DISPLAY"), error);
    g_free(session_type);
    return valid;

fail:
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                "Unable to validate current logind session (%d)", result);
    g_free(session_type);
    g_clear_pointer(session_id, g_free);
    return FALSE;
}

int main(void)
{
    GError *error = NULL;
    gchar *session_id = NULL;
    if (!current_session_identity(&session_id, &error)) {
        g_printerr("maccontrold-session: %s\n", error->message);
        g_clear_error(&error);
        return 1;
    }
    McSessionProbe *probe = mc_session_probe_new(
        MC_SESSION_DISPLAY_PROBE_PATH, NULL, &error);
    if (!probe) {
        g_printerr("maccontrold-session: %s\n", error->message);
        g_clear_error(&error);
        g_free(session_id);
        return 1;
    }
    McSessionDisplayPipeline *pipeline = mc_session_display_pipeline_new(
        NULL, NULL, mc_session_probe_query, probe, mc_session_probe_free,
        NULL, NULL, NULL, &error);
    if (!pipeline) {
        g_printerr("maccontrold-session: %s\n", error->message);
        g_clear_error(&error);
        mc_session_probe_free(probe);
        g_free(session_id);
        return 1;
    }
    SessionApp app = {.pipeline = pipeline};
#ifdef MC_SESSION_HAVE_RANDR_WATCHER
    app.randr_events = mc_session_randr_events_new(NULL, NULL, randr_changed,
                                                    &app, NULL, &error);
    if (!app.randr_events) {
        g_debug("RandR event watcher unavailable; periodic snapshots remain enabled: %s",
                error ? error->message : "unknown error");
        g_clear_error(&error);
    }
#endif
    McSessionSupervisor *supervisor = mc_session_supervisor_new(session_id,
        getuid(), 1000U, 30000U, bus_state_changed, &app, NULL, &error);
    g_free(session_id);
    if (!supervisor) {
        g_printerr("maccontrold-session: %s\n", error->message);
        g_clear_error(&error);
#ifdef MC_SESSION_HAVE_RANDR_WATCHER
        if (app.randr_events) mc_session_randr_events_free(app.randr_events);
#endif
        mc_session_display_pipeline_free(pipeline);
        return 1;
    }
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    guint term_source = g_unix_signal_add(SIGTERM, stop_loop, loop);
    guint int_source = g_unix_signal_add(SIGINT, stop_loop, loop);
    guint refresh_source = g_timeout_add_seconds(2U, refresh_display, &app);
    g_main_loop_run(loop);
    if (term_source) g_source_remove(term_source);
    if (int_source) g_source_remove(int_source);
    if (refresh_source) g_source_remove(refresh_source);
#ifdef MC_SESSION_HAVE_RANDR_WATCHER
    if (app.randr_events) mc_session_randr_events_free(app.randr_events);
#endif
    mc_session_display_pipeline_set_service(pipeline, NULL);
    mc_session_supervisor_free(supervisor);
    mc_session_display_pipeline_free(pipeline);
    g_main_loop_unref(loop);
    return 0;
}
