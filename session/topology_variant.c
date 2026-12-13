#include "topology_variant.h"

static gchar *make_identifier(const gchar *prefix, const gchar *name,
                              GError **error)
{
    gsize prefix_length = strlen(prefix);
    gsize name_length = strlen(name);
    if (name_length > MC_TOPOLOGY_NAME_MAX_BYTES - prefix_length) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Topology identifier exceeds API bounds");
        return NULL;
    }
    gchar *identifier = g_strconcat(prefix, name, NULL);
    if (!identifier) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate topology identifier");
        return NULL;
    }
    return identifier;
}

static void add_mode_properties(GVariantBuilder *properties,
                                const McTopologyMode *mode)
{
    g_variant_builder_add(properties, "{sv}", "width",
                          g_variant_new_uint32(mode->width));
    g_variant_builder_add(properties, "{sv}", "height",
                          g_variant_new_uint32(mode->height));
    gboolean timing_available = mc_topology_mode_timing_available(mode);
    g_variant_builder_add(properties, "{sv}", "refresh-available",
                          g_variant_new_boolean(timing_available));
    if (timing_available)
        g_variant_builder_add(properties, "{sv}", "refresh-hz",
                              g_variant_new_double(
                                  mc_topology_mode_rate_hz(mode)));
}

GVariant *mc_topology_to_variant(const McTopologyInput *topology,
                                 GError **error)
{
    if (!mc_topology_validate(topology, error)) return NULL;
    GVariantBuilder result;
    g_variant_builder_init(&result, G_VARIANT_TYPE("a{sv}"));

    GVariantBuilder monitors;
    g_variant_builder_init(&monitors, G_VARIANT_TYPE("a(sa{sv})"));
    gint64 min_x = 0, min_y = 0, max_x = 0, max_y = 0;
    gboolean have_active = FALSE;
    for (gsize i = 0; i < topology->monitor_count; i++) {
        const McTopologyMonitor *monitor = &topology->monitors[i];
        GVariantBuilder properties;
        g_variant_builder_init(&properties, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&properties, "{sv}", "name",
                              g_variant_new_string(monitor->name));
        g_variant_builder_add(&properties, "{sv}", "x",
                              g_variant_new_int32(monitor->x));
        g_variant_builder_add(&properties, "{sv}", "y",
                              g_variant_new_int32(monitor->y));
        g_variant_builder_add(&properties, "{sv}", "width",
                              g_variant_new_uint32(monitor->width));
        g_variant_builder_add(&properties, "{sv}", "height",
                              g_variant_new_uint32(monitor->height));
        if (monitor->physical_width_mm && monitor->physical_height_mm) {
            gdouble dpi_x = 0.0, dpi_y = 0.0;
            g_variant_builder_add(&properties, "{sv}",
                "reported-physical-width-mm",
                g_variant_new_uint32(monitor->physical_width_mm));
            g_variant_builder_add(&properties, "{sv}",
                "reported-physical-height-mm",
                g_variant_new_uint32(monitor->physical_height_mm));
            if (mc_topology_reported_dpi(monitor, &dpi_x, &dpi_y)) {
                g_variant_builder_add(&properties, "{sv}", "estimated-dpi-x",
                                      g_variant_new_double(dpi_x));
                g_variant_builder_add(&properties, "{sv}", "estimated-dpi-y",
                                      g_variant_new_double(dpi_y));
            }
        }
        g_variant_builder_add(&properties, "{sv}", "active",
                              g_variant_new_boolean(monitor->active));
        g_variant_builder_add(&properties, "{sv}", "primary",
                              g_variant_new_boolean(monitor->primary));
        g_variant_builder_add(&properties, "{sv}", "rotation-degrees",
                              g_variant_new_uint32(monitor->rotation_degrees));
        g_variant_builder_add(&properties, "{sv}", "reflected-x",
                              g_variant_new_boolean(monitor->reflected_x));
        g_variant_builder_add(&properties, "{sv}", "reflected-y",
                              g_variant_new_boolean(monitor->reflected_y));
        GVariantBuilder outputs;
        g_variant_builder_init(&outputs, G_VARIANT_TYPE("as"));
        for (gsize j = 0; j < monitor->output_count; j++)
            g_variant_builder_add(&outputs, "s", monitor->output_names[j]);
        g_variant_builder_add(&properties, "{sv}", "outputs",
                              g_variant_builder_end(&outputs));
        gchar *identifier = make_identifier("monitor:", monitor->name, error);
        if (!identifier) {
            g_variant_builder_clear(&properties);
            g_variant_builder_clear(&monitors);
            g_variant_builder_clear(&result);
            return NULL;
        }
        g_variant_builder_add(&monitors, "(s@a{sv})", identifier,
                              g_variant_builder_end(&properties));
        g_free(identifier);
        if (monitor->active) {
            gint64 right = (gint64)monitor->x + monitor->width;
            gint64 bottom = (gint64)monitor->y + monitor->height;
            if (!have_active) {
                min_x = monitor->x;
                min_y = monitor->y;
                max_x = right;
                max_y = bottom;
                have_active = TRUE;
            } else {
                min_x = MIN(min_x, monitor->x);
                min_y = MIN(min_y, monitor->y);
                max_x = MAX(max_x, right);
                max_y = MAX(max_y, bottom);
            }
        }
    }

    GVariantBuilder outputs;
    g_variant_builder_init(&outputs, G_VARIANT_TYPE("a(sa{sv})"));
    for (gsize i = 0; i < topology->output_count; i++) {
        const McTopologyOutput *output = &topology->outputs[i];
        GVariantBuilder properties;
        g_variant_builder_init(&properties, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&properties, "{sv}", "name",
                              g_variant_new_string(output->name));
        g_variant_builder_add(&properties, "{sv}", "active",
                              g_variant_new_boolean(output->active));
        if (output->current_mode)
            g_variant_builder_add(&properties, "{sv}", "current-mode",
                                  g_variant_new_string(output->current_mode));
        if (output->current_transform_state)
            g_variant_builder_add(&properties, "{sv}",
                "current-transform-state",
                g_variant_new_string(output->current_transform_state));
        GVariantBuilder modes;
        g_variant_builder_init(&modes, G_VARIANT_TYPE("a(sa{sv})"));
        for (gsize j = output->mode_offset;
             j < (gsize)output->mode_offset + output->mode_count; j++) {
            GVariantBuilder mode_properties;
            g_variant_builder_init(&mode_properties, G_VARIANT_TYPE("a{sv}"));
            add_mode_properties(&mode_properties, &topology->modes[j]);
            g_variant_builder_add(&modes, "(s@a{sv})", topology->modes[j].name,
                                  g_variant_builder_end(&mode_properties));
        }
        g_variant_builder_add(&properties, "{sv}", "modes",
                              g_variant_builder_end(&modes));
        gchar *identifier = make_identifier("output:", output->name, error);
        if (!identifier) {
            g_variant_builder_clear(&properties);
            g_variant_builder_clear(&outputs);
            g_variant_builder_clear(&monitors);
            g_variant_builder_clear(&result);
            return NULL;
        }
        g_variant_builder_add(&outputs, "(s@a{sv})", identifier,
                              g_variant_builder_end(&properties));
        g_free(identifier);
    }
    GVariantBuilder providers;
    g_variant_builder_init(&providers, G_VARIANT_TYPE("a(sa{sv})"));
    for (gsize i = 0; i < topology->provider_count; i++) {
        GVariantBuilder properties;
        g_variant_builder_init(&properties, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&properties, "{sv}", "name",
                              g_variant_new_string(topology->providers[i].name));
        gchar *identifier = make_identifier("provider:",
            topology->providers[i].name, error);
        if (!identifier) {
            g_variant_builder_clear(&properties);
            g_variant_builder_clear(&providers);
            g_variant_builder_clear(&outputs);
            g_variant_builder_clear(&monitors);
            g_variant_builder_clear(&result);
            return NULL;
        }
        g_variant_builder_add(&providers, "(s@a{sv})", identifier,
                              g_variant_builder_end(&properties));
        g_free(identifier);
    }
    g_variant_builder_add(&result, "{sv}", "monitors",
                          g_variant_builder_end(&monitors));
    g_variant_builder_add(&result, "{sv}", "outputs",
                          g_variant_builder_end(&outputs));
    g_variant_builder_add(&result, "{sv}", "providers",
                          g_variant_builder_end(&providers));
    g_variant_builder_add(&result, "{sv}", "provider-state",
                          g_variant_new_string("fresh"));
    if (topology->randr_major > 0U) {
        g_variant_builder_add(&result, "{sv}", "randr-major",
                              g_variant_new_uint32(topology->randr_major));
        g_variant_builder_add(&result, "{sv}", "randr-minor",
                              g_variant_new_uint32(topology->randr_minor));
    }
    g_variant_builder_add(&result, "{sv}", "snapshot-age-usec",
                          g_variant_new_uint64(0));
    g_variant_builder_add(&result, "{sv}", "screen-x",
                          g_variant_new_int32(have_active ? (gint32)min_x : 0));
    g_variant_builder_add(&result, "{sv}", "screen-y",
                          g_variant_new_int32(have_active ? (gint32)min_y : 0));
    g_variant_builder_add(&result, "{sv}", "screen-width",
                          g_variant_new_uint32(have_active
                              ? (guint32)(max_x - min_x) : 0U));
    g_variant_builder_add(&result, "{sv}", "screen-height",
                          g_variant_new_uint32(have_active
                              ? (guint32)(max_y - min_y) : 0U));
    GVariant *variant = g_variant_ref_sink(g_variant_builder_end(&result));
    if (g_variant_get_size(variant) > MC_TOPOLOGY_MAX_RESPONSE_BYTES) {
        g_variant_unref(variant);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Topology response exceeds one MiB");
        return NULL;
    }
    return variant;
}
