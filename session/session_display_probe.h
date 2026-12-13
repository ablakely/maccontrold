#ifndef MACCONTROLD_SESSION_DISPLAY_PROBE_H
#define MACCONTROLD_SESSION_DISPLAY_PROBE_H

#include <gio/gio.h>
#include <X11/Xlib.h>

GVariant *mc_session_display_probe_snapshot(Display *display, Window root,
                                             GError **error);

#endif
