#ifndef MACCONTROLD_SESSION_XSETTINGS_H
#define MACCONTROLD_SESSION_XSETTINGS_H

#include <gio/gio.h>
#include <X11/Xlib.h>

#define MC_XSETTINGS_MAX_BYTES (1024U * 1024U)
#define MC_XSETTINGS_MAX_RECORDS 4096U

typedef struct {
    gboolean gtk_window_scale_available;
    guint gtk_window_scale;
    gboolean xft_dpi_available;
    gdouble xft_dpi;
} McXsettingsObservations;

gboolean mc_xsettings_parse(const guint8 *data, gsize length,
                            McXsettingsObservations *observations);
gboolean mc_xsettings_read(Display *display, gint screen,
                           McXsettingsObservations *observations);

#endif
