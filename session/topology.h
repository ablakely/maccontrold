#ifndef MACCONTROLD_SESSION_TOPOLOGY_H
#define MACCONTROLD_SESSION_TOPOLOGY_H

#include <gio/gio.h>

#define MC_TOPOLOGY_MAX_MONITORS 16U
#define MC_TOPOLOGY_MAX_OUTPUTS 64U
#define MC_TOPOLOGY_MAX_PROVIDERS 16U
#define MC_TOPOLOGY_MAX_MODES 128U
#define MC_TOPOLOGY_NAME_MAX_BYTES 128U

typedef struct {
    const gchar *name;
    gint x;
    gint y;
    guint width;
    guint height;
    gboolean active;
    gboolean primary;
    guint rotation_degrees;
    gboolean reflected_x;
    gboolean reflected_y;
    guint output_count;
    const gchar *const *output_names;
    guint physical_width_mm;
    guint physical_height_mm;
} McTopologyMonitor;

typedef struct {
    const gchar *name;
    guint mode_count;
    guint mode_offset;
    gboolean active;
    const gchar *current_mode;
    const gchar *provider_name;
    const gchar *current_transform_state;
} McTopologyOutput;

typedef struct {
    const gchar *name;
} McTopologyProvider;

typedef struct {
    const gchar *name;
    guint width;
    guint height;
    guint64 dot_clock_hz;
    guint h_total;
    guint v_total;
} McTopologyMode;

typedef struct {
    const McTopologyMonitor *monitors;
    gsize monitor_count;
    const McTopologyOutput *outputs;
    gsize output_count;
    const McTopologyMode *modes;
    gsize mode_count;
    const McTopologyProvider *providers;
    gsize provider_count;
    guint randr_major;
    guint randr_minor;
} McTopologyInput;

gboolean mc_topology_validate(const McTopologyInput *input, GError **error);
gdouble mc_topology_mode_rate_hz(const McTopologyMode *mode);
gboolean mc_topology_mode_timing_available(const McTopologyMode *mode);
gboolean mc_topology_reported_dpi(const McTopologyMonitor *monitor,
                                  gdouble *dpi_x, gdouble *dpi_y);

#endif
