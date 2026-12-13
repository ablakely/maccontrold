#include "randr_events.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/Xrandr.h>
#include <glib.h>

static GMainLoop *loop;
static guint changed_batches;
static guint timer_ticks;
static guint watchdog_id;

static void changed(gpointer data)
{
    (void)data;
    changed_batches++;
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
    Display *display = XOpenDisplay(NULL);
    if (!display) {
        g_printerr("unable to open X display for RandR event test\n");
        return 2;
    }
    GError *error = NULL;
    McSessionRandrEvents *events = mc_session_randr_events_new(NULL, NULL,
        changed, NULL, NULL, &error);
    if (!events) {
        g_printerr("unable to subscribe to RandR events: %s\n",
                   error ? error->message : "unknown error");
        g_clear_error(&error);
        XCloseDisplay(display);
        return 3;
    }
    create_output_property_notifications(display);
    loop = g_main_loop_new(NULL, FALSE);
    guint timer = g_timeout_add(1U, tick, NULL);
    watchdog_id = g_timeout_add(100U, watchdog_expired, loop);
    g_main_loop_run(loop);
    g_source_remove(timer);
    if (watchdog_id) g_source_remove(watchdog_id);
    gboolean ok = changed_batches >= 3U && timer_ticks > 0U;
    if (!ok)
        g_printerr("RandR event delivery was incomplete or starved the main loop (batches=%u ticks=%u)\n",
                   changed_batches, timer_ticks);
    mc_session_randr_events_free(events);
    g_main_loop_unref(loop);
    XCloseDisplay(display);
    return ok ? 0 : 1;
}
