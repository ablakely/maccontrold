#ifndef MACCONTROLD_SESSION_XRANDR_SNAPSHOT_H
#define MACCONTROLD_SESSION_XRANDR_SNAPSHOT_H

#include "topology.h"
#include <X11/Xlib.h>

typedef struct _McXrandrSnapshot McXrandrSnapshot;

McXrandrSnapshot *mc_xrandr_snapshot_new(Display *display, Window root,
                                         GError **error);
const McTopologyInput *mc_xrandr_snapshot_get_topology(
    const McXrandrSnapshot *snapshot);
void mc_xrandr_snapshot_free(McXrandrSnapshot *snapshot);
gboolean mc_xrandr_snapshot_get_global_xft_dpi(
    const McXrandrSnapshot *snapshot, gdouble *dpi);
gboolean mc_xrandr_parse_global_xft_dpi(const gchar *resources,
                                       gsize resources_length,
                                       gdouble *dpi);

#endif
