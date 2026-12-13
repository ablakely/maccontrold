#include "maccontrold.h"

#include <math.h>

static gboolean lookup_double(GVariant *properties, const gchar *name,
                              gdouble *value)
{
    GVariant *variant = g_variant_lookup_value(properties, name,
                                                G_VARIANT_TYPE_DOUBLE);
    if (!variant) return FALSE;
    g_variant_get(variant, "d", value);
    g_variant_unref(variant);
    return isfinite(*value);
}

static const gchar *device_state_name(guint32 state)
{
    switch (state) {
    case 1U: return "charging";
    case 2U: return "discharging";
    case 3U: return "empty";
    case 4U: return "fully-charged";
    case 5U: return "pending-charge";
    case 6U: return "pending-discharge";
    default: return "unknown";
    }
}

GVariant *mc_upower_status(GVariant *upower_properties,
                           GVariant *device_properties, GError **error)
{
    if (!upower_properties ||
        !g_variant_is_of_type(upower_properties, G_VARIANT_TYPE("a{sv}")) ||
        (device_properties &&
         !g_variant_is_of_type(device_properties, G_VARIANT_TYPE("a{sv}")))) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "UPower properties have an invalid type");
        return NULL;
    }
    if (g_variant_get_size(upower_properties) > 64U * 1024U ||
        (device_properties &&
         g_variant_get_size(device_properties) > 64U * 1024U)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "UPower properties exceed the size limit");
        return NULL;
    }

    GVariantBuilder status;
    g_variant_builder_init(&status, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&status, "{sv}", "provider-available",
                          g_variant_new_boolean(TRUE));
    g_variant_builder_add(&status, "{sv}", "provider-state",
                          g_variant_new_string("fresh"));
    GVariant *on_battery = g_variant_lookup_value(upower_properties,
        "OnBattery", G_VARIANT_TYPE_BOOLEAN);
    if (on_battery) {
        gboolean value = FALSE;
        g_variant_get(on_battery, "b", &value);
        g_variant_builder_add(&status, "{sv}", "on-battery",
                              g_variant_new_boolean(value));
        g_variant_unref(on_battery);
    }

    gboolean present = FALSE;
    if (device_properties) {
        GVariant *present_value = g_variant_lookup_value(device_properties,
            "IsPresent", G_VARIANT_TYPE_BOOLEAN);
        if (present_value) {
            g_variant_get(present_value, "b", &present);
            g_variant_builder_add(&status, "{sv}", "battery-present",
                                  g_variant_new_boolean(present));
            g_variant_unref(present_value);
        }
        if (present) {
            gdouble percentage = 0.0;
            if (lookup_double(device_properties, "Percentage", &percentage) &&
                percentage >= 0.0 && percentage <= 100.0)
                g_variant_builder_add(&status, "{sv}", "battery-percentage",
                                      g_variant_new_double(percentage));
            guint32 state = 0U;
            if (g_variant_lookup(device_properties, "State", "u", &state)) {
                g_variant_builder_add(&status, "{sv}", "battery-state-code",
                                      g_variant_new_uint32(state));
                g_variant_builder_add(&status, "{sv}", "battery-state",
                    g_variant_new_string(device_state_name(state)));
            }
            static const struct {
                const gchar *source;
                const gchar *target;
            } energy_fields[] = {
                { "Energy", "battery-energy-wh" },
                { "EnergyFull", "battery-energy-full-wh" },
                { "EnergyFullDesign", "battery-energy-design-wh" },
                { "EnergyRate", "battery-energy-rate-w" }
            };
            for (gsize i = 0; i < G_N_ELEMENTS(energy_fields); i++) {
                gdouble value = 0.0;
                if (lookup_double(device_properties, energy_fields[i].source,
                                  &value) && value >= 0.0 && value <= 1.0e7)
                    g_variant_builder_add(&status, "{sv}",
                        energy_fields[i].target, g_variant_new_double(value));
            }
            gint64 seconds = 0;
            if (g_variant_lookup(device_properties, "TimeToEmpty", "x",
                                 &seconds) && seconds >= 0 &&
                seconds <= 10LL * 365LL * 24LL * 60LL * 60LL)
                g_variant_builder_add(&status, "{sv}", "time-to-empty-sec",
                                      g_variant_new_int64(seconds));
            seconds = 0;
            if (g_variant_lookup(device_properties, "TimeToFull", "x",
                                 &seconds) && seconds >= 0 &&
                seconds <= 10LL * 365LL * 24LL * 60LL * 60LL)
                g_variant_builder_add(&status, "{sv}", "time-to-full-sec",
                                      g_variant_new_int64(seconds));
        }
    }
    if (!device_properties || !present)
        g_variant_builder_add(&status, "{sv}", "battery-data-state",
                              g_variant_new_string("unavailable"));
    else
        g_variant_builder_add(&status, "{sv}", "battery-data-state",
                              g_variant_new_string("available"));
    return g_variant_builder_end(&status);
}
