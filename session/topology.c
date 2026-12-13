#include "topology.h"

#include <math.h>
#include <string.h>

static gboolean fail(GError **error, const gchar *message)
{
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, message);
    return FALSE;
}

static gboolean valid_name(const gchar *name)
{
    if (!name || !name[0] || strlen(name) > MC_TOPOLOGY_NAME_MAX_BYTES ||
        !g_utf8_validate(name, -1, NULL))
        return FALSE;
    for (const gchar *p = name; *p; p = g_utf8_next_char(p))
        if (g_unichar_iscntrl(g_utf8_get_char(p))) return FALSE;
    return TRUE;
}

static gboolean unique_names(const gchar *const *names, gsize count)
{
    for (gsize i = 0; i < count; i++)
        for (gsize j = i + 1U; j < count; j++)
            if (g_str_equal(names[i], names[j])) return FALSE;
    return TRUE;
}

gdouble mc_topology_mode_rate_hz(const McTopologyMode *mode)
{
    if (!mode || !mode->dot_clock_hz || !mode->h_total || !mode->v_total)
        return 0.0;
    return (gdouble)mode->dot_clock_hz /
           ((gdouble)mode->h_total * (gdouble)mode->v_total);
}

gboolean mc_topology_mode_timing_available(const McTopologyMode *mode)
{
    return mode && mode->dot_clock_hz && mode->h_total && mode->v_total;
}

gboolean mc_topology_reported_dpi(const McTopologyMonitor *monitor,
                                  gdouble *dpi_x, gdouble *dpi_y)
{
    if (!monitor || !dpi_x || !dpi_y || !monitor->width || !monitor->height ||
        !monitor->physical_width_mm || !monitor->physical_height_mm)
        return FALSE;
    gdouble x = (gdouble)monitor->width * 25.4 /
                (gdouble)monitor->physical_width_mm;
    gdouble y = (gdouble)monitor->height * 25.4 /
                (gdouble)monitor->physical_height_mm;
    /* Reject nonsensical DDX/EDID sizes; preserve raw geometry separately. */
    if (!isfinite(x) || !isfinite(y) || x < 20.0 || x > 1000.0 ||
        y < 20.0 || y > 1000.0)
        return FALSE;
    *dpi_x = x;
    *dpi_y = y;
    return TRUE;
}

gboolean mc_topology_validate(const McTopologyInput *input, GError **error)
{
    if (!input || input->monitor_count > MC_TOPOLOGY_MAX_MONITORS ||
        input->output_count > MC_TOPOLOGY_MAX_OUTPUTS ||
        input->provider_count > MC_TOPOLOGY_MAX_PROVIDERS ||
        input->mode_count > MC_TOPOLOGY_MAX_OUTPUTS * MC_TOPOLOGY_MAX_MODES)
        return fail(error, "Topology exceeds supported object bounds");
    if ((input->monitor_count && !input->monitors) ||
        (input->output_count && !input->outputs) ||
        (input->provider_count && !input->providers) ||
        (input->mode_count && !input->modes))
        return fail(error, "Topology array is missing");
    if (input->randr_major == 0U && input->randr_minor != 0U)
        return fail(error, "RandR version is incomplete");

    const gchar *monitor_names[MC_TOPOLOGY_MAX_MONITORS];
    guint primary_count = 0U;
    for (gsize i = 0; i < input->monitor_count; i++) {
        const McTopologyMonitor *m = &input->monitors[i];
        if (!valid_name(m->name) || m->width > G_MAXINT || m->height > G_MAXINT ||
            (m->rotation_degrees != 0U && m->rotation_degrees != 90U &&
             m->rotation_degrees != 180U && m->rotation_degrees != 270U) ||
            m->output_count > MC_TOPOLOGY_MAX_OUTPUTS ||
            (m->output_count && !m->output_names) ||
            (m->active && (!m->width || !m->height || !m->output_count)) ||
            (m->primary && !m->active))
            return fail(error, "Monitor has invalid identity or geometry");
        if ((gint64)m->x + m->width > G_MAXINT ||
            (gint64)m->y + m->height > G_MAXINT ||
            (gint64)m->x + m->width < G_MININT ||
            (gint64)m->y + m->height < G_MININT)
            return fail(error, "Monitor geometry overflows signed coordinates");
        monitor_names[i] = m->name;
        if (m->primary) primary_count++;
        for (gsize j = 0; j < m->output_count; j++) {
            if (!valid_name(m->output_names[j]))
                return fail(error, "Monitor has an invalid output reference");
            for (gsize k = j + 1U; k < m->output_count; k++)
                if (g_strcmp0(m->output_names[j], m->output_names[k]) == 0)
                    return fail(error, "Monitor has duplicate output references");
        }
    }
    if (!unique_names(monitor_names, input->monitor_count))
        return fail(error, "Monitor names are duplicated");
    if (primary_count > 1U)
        return fail(error, "Multiple primary monitors are reported");

    const gchar *output_names[MC_TOPOLOGY_MAX_OUTPUTS];
    for (gsize i = 0; i < input->output_count; i++) {
        const McTopologyOutput *o = &input->outputs[i];
        if (!valid_name(o->name) || o->mode_count > MC_TOPOLOGY_MAX_MODES ||
            o->mode_offset > input->mode_count ||
            o->mode_count > input->mode_count - o->mode_offset ||
            (o->active && !valid_name(o->current_mode)) ||
            (o->provider_name && !valid_name(o->provider_name)) ||
            (o->current_transform_state &&
             !g_str_equal(o->current_transform_state, "identity") &&
             !g_str_equal(o->current_transform_state, "non-identity")))
            return fail(error, "Output has invalid identity or mode count");
        output_names[i] = o->name;
        if (o->provider_name) {
            gboolean found = FALSE;
            for (gsize j = 0; j < input->provider_count; j++)
                if (g_strcmp0(o->provider_name, input->providers[j].name) == 0)
                    found = TRUE;
            if (!found)
                return fail(error, "Output references an unknown provider");
        }
    }
    if (!unique_names(output_names, input->output_count))
        return fail(error, "Output names are duplicated");

    const gchar *provider_names[MC_TOPOLOGY_MAX_PROVIDERS];
    for (gsize i = 0; i < input->provider_count; i++) {
        if (!valid_name(input->providers[i].name))
            return fail(error, "Provider has an invalid identity");
        provider_names[i] = input->providers[i].name;
    }
    if (!unique_names(provider_names, input->provider_count))
        return fail(error, "Provider names are duplicated");

    for (gsize i = 0; i < input->monitor_count; i++) {
        const McTopologyMonitor *m = &input->monitors[i];
        for (gsize j = 0; j < m->output_count; j++) {
            gboolean found = FALSE;
            for (gsize k = 0; k < input->output_count; k++)
                if (g_strcmp0(m->output_names[j], input->outputs[k].name) == 0)
                    found = TRUE;
            if (!found)
                return fail(error, "Monitor references an unknown output");
        }
    }

    for (gsize i = 0; i < input->mode_count; i++) {
        const McTopologyMode *m = &input->modes[i];
        if (!valid_name(m->name) || !m->width || !m->height ||
            m->width > G_MAXINT || m->height > G_MAXINT)
            return fail(error, "Mode has invalid dimensions or timing");
        gboolean any_timing = m->dot_clock_hz || m->h_total || m->v_total;
        if (any_timing && !mc_topology_mode_timing_available(m))
            return fail(error, "Mode has incomplete timing data");
        if (!any_timing) continue;
        gdouble rate = mc_topology_mode_rate_hz(m);
        if (!isfinite(rate) || rate < 1.0 || rate > 1000.0)
            return fail(error, "Mode refresh rate is outside supported bounds");
    }
    for (gsize i = 0; i < input->output_count; i++) {
        const McTopologyOutput *o = &input->outputs[i];
        if (!o->active) continue;
        gboolean found = FALSE;
        for (gsize j = o->mode_offset;
             j < (gsize)o->mode_offset + o->mode_count; j++)
            if (g_strcmp0(o->current_mode, input->modes[j].name) == 0)
                found = TRUE;
        if (!found)
            return fail(error, "Active output references an unknown current mode");
    }
    return TRUE;
}
