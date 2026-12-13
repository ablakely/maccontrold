#include "randr_events.h"
#include "session_display_pipeline.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/Xrandr.h>
#include <glib.h>

static GMainLoop *loop;
static guint changed_batches;
static guint timer_ticks;
static guint watchdog_id;
static gint query_count;
static McSessionDisplayPipeline *pipeline;
static McSessionRandrEvents *events;
static gboolean disconnected_seen;
static gboolean reconnected;
static const gchar *disconnected_marker;
static const gchar *restart_display_file;

static void changed(gpointer data)
{
    (void)data;
    changed_batches++;
    mc_session_display_pipeline_invalidate(pipeline);
}

static GVariant *synthetic_query(GCancellable *cancellable, gpointer data,
                                 GError **error)
{
    (void)cancellable;
    (void)data;
    (void)error;
    g_atomic_int_inc(&query_count);
    GVariantBuilder result;
    g_variant_builder_init(&result, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&result, "{sv}", "synthetic",
                          g_variant_new_boolean(TRUE));
    return g_variant_ref_sink(g_variant_builder_end(&result));
}

static void query_published(guint64 generation, gboolean published,
                            const gchar *detail, gpointer data)
{
    (void)generation;
    (void)published;
    (void)detail;
    (void)data;
    g_main_loop_quit(loop);
}

static gboolean tick(gpointer data)
{
    (void)data;
    timer_ticks++;
    return G_SOURCE_CONTINUE;
}

static gboolean watchdog_expired(gpointer data)
{
    g_main_loop_quit(data);
    watchdog_id = 0U;
    return G_SOURCE_REMOVE;
}

static gboolean reconnect_poll(gpointer data)
{
    if (events && mc_session_randr_events_is_connected(events))
        return G_SOURCE_CONTINUE;
    if (events) {
        mc_session_randr_events_free(events);
        events = NULL;
    }
    if (!disconnected_seen) {
        GError *error = NULL;
        if (!g_file_set_contents(disconnected_marker, "disconnected", -1,
                                 &error)) {
            g_printerr("unable to write disconnect marker: %s\n",
                       error->message);
            g_clear_error(&error);
            g_main_loop_quit(data);
            return G_SOURCE_REMOVE;
        }
        disconnected_seen = TRUE;
    }
    gchar *display_name = NULL;
    if (!g_file_get_contents(restart_display_file, &display_name, NULL, NULL))
        return G_SOURCE_CONTINUE;
    g_strstrip(display_name);
    GError *error = NULL;
    events = mc_session_randr_events_new(display_name, NULL, changed, NULL,
                                          NULL, &error);
    g_free(display_name);
    if (!events) {
        g_clear_error(&error);
        return G_SOURCE_CONTINUE;
    }
    reconnected = mc_session_randr_events_is_connected(events);
    if (reconnected) g_main_loop_quit(data);
    return reconnected ? G_SOURCE_REMOVE : G_SOURCE_CONTINUE;
}

static void create_output_property_notifications(Display *display)
{
    XRRScreenResources *resources = XRRGetScreenResourcesCurrent(display,
        DefaultRootWindow(display));
    g_assert_nonnull(resources);
    g_assert_cmpint(resources->noutput, >, 0);
    Atom property = XInternAtom(display, "MACCONTROL_TEST_PROPERTY", False);
    XRRConfigureOutputProperty(display, resources->outputs[0], property,
                               False, False, 0, NULL);
    XSync(display, False);
    for (guint i = 0; i < 200U; i++) {
        long value = (long)i;
        XRRChangeOutputProperty(display, resources->outputs[0], property,
            XA_INTEGER, 32, PropModeReplace,
            (const unsigned char *)&value, 1);
        XSync(display, False);
    }
    XRRDeleteOutputProperty(display, resources->outputs[0], property);
    XSync(display, False);
    XRRFreeScreenResources(resources);
}

int main(void)
{
    GError *error = NULL;
    pipeline = mc_session_display_pipeline_new(NULL, NULL, synthetic_query,
        NULL, NULL, query_published, NULL, NULL, &error);
    if (!pipeline) {
        g_printerr("unable to create display refresh pipeline: %s\n",
                   error ? error->message : "unknown error");
        g_clear_error(&error);
        return 2;
    }
    Display *display = XOpenDisplay(NULL);
    if (!display) {
        g_printerr("unable to open X display for RandR event test\n");
        mc_session_display_pipeline_free(pipeline);
        return 3;
    }
    events = mc_session_randr_events_new(NULL, NULL,
        changed, NULL, NULL, &error);
    if (!events) {
        g_printerr("unable to subscribe to RandR events: %s\n",
                   error ? error->message : "unknown error");
        g_clear_error(&error);
        XCloseDisplay(display);
        mc_session_display_pipeline_free(pipeline);
        return 4;
    }
    create_output_property_notifications(display);
    loop = g_main_loop_new(NULL, FALSE);
    guint timer = g_timeout_add(1U, tick, NULL);
    watchdog_id = g_timeout_add(2000U, watchdog_expired, loop);
    g_main_loop_run(loop);
    g_source_remove(timer);
    if (watchdog_id) g_source_remove(watchdog_id);
    gboolean ok = changed_batches >= 3U && timer_ticks > 0U &&
                   g_atomic_int_get(&query_count) > 0;
    if (!ok)
        g_printerr("RandR event delivery was incomplete or starved the main loop (batches=%u ticks=%u)\n",
                   changed_batches, timer_ticks);
    disconnected_marker = g_getenv("MC_RANDR_DISCONNECTED_MARKER");
    restart_display_file = g_getenv("MC_RANDR_RESTART_DISPLAY_FILE");
    const gchar *ready_marker = g_getenv("MC_RANDR_READY_MARKER");
    if (ok && ready_marker && disconnected_marker && restart_display_file) {
        XCloseDisplay(display);
        display = NULL;
        if (!g_file_set_contents(ready_marker, "ready", -1, &error)) {
            g_printerr("unable to write ready marker: %s\n", error->message);
            g_clear_error(&error);
            ok = FALSE;
        } else {
            guint poll_id = g_timeout_add(20U, reconnect_poll, loop);
            watchdog_id = g_timeout_add(5000U, watchdog_expired, loop);
            g_main_loop_run(loop);
            g_source_remove(poll_id);
            if (watchdog_id) g_source_remove(watchdog_id);
            watchdog_id = 0U;
            ok = reconnected && events &&
                 mc_session_randr_events_is_connected(events);
        }
    }
    mc_session_randr_events_free(events);
    mc_session_display_pipeline_free(pipeline);
    g_main_loop_unref(loop);
    if (display) XCloseDisplay(display);
    return ok ? 0 : 1;
}
