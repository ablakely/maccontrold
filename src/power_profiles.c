#include "maccontrold.h"

#include <string.h>

static gboolean valid_profile_name(const gchar *name)
{
    return name && *name && strlen(name) <= 64U &&
        g_utf8_validate(name, -1, NULL);
}

GVariant *mc_power_profiles_status(GVariant *properties, GError **error)
{
    if (!properties ||
        !g_variant_is_of_type(properties, G_VARIANT_TYPE("a{sv}"))) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Power profile properties have an invalid type");
        return NULL;
    }
    if (g_variant_get_size(properties) > 256U * 1024U) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Power profile properties exceed the size limit");
        return NULL;
    }
    const gchar *active = NULL;
    if (!g_variant_lookup(properties, "ActiveProfile", "&s", &active) ||
        !valid_profile_name(active)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Power profile ActiveProfile is missing or invalid");
        return NULL;
    }
    GVariant *profiles = g_variant_lookup_value(properties, "Profiles",
                                                 G_VARIANT_TYPE("aa{sv}"));
    if (!profiles || g_variant_n_children(profiles) > 16U) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Power profile list is missing or out of bounds");
        g_clear_pointer(&profiles, g_variant_unref);
        return NULL;
    }
    GVariantBuilder available;
    g_variant_builder_init(&available, G_VARIANT_TYPE("as"));
    for (gsize i = 0; i < g_variant_n_children(profiles); i++) {
        GVariant *entry = g_variant_get_child_value(profiles, i);
        const gchar *name = NULL;
        const gchar *driver = NULL;
        gboolean valid = g_variant_lookup(entry, "Profile", "&s", &name) &&
            valid_profile_name(name) &&
            g_variant_lookup(entry, "Driver", "&s", &driver) &&
            valid_profile_name(driver);
        if (!valid) {
            g_variant_unref(entry);
            g_variant_unref(profiles);
            g_variant_builder_clear(&available);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Power profile entry is malformed");
            return NULL;
        }
        for (gsize earlier = 0; earlier < i; earlier++) {
            GVariant *prior = g_variant_get_child_value(profiles, earlier);
            const gchar *prior_name = NULL;
            g_variant_lookup(prior, "Profile", "&s", &prior_name);
            gboolean duplicate = g_strcmp0(name, prior_name) == 0;
            g_variant_unref(prior);
            if (duplicate) {
                g_variant_unref(entry);
                g_variant_unref(profiles);
                g_variant_builder_clear(&available);
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                    "Power profile list contains duplicate names");
                return NULL;
            }
        }
        g_variant_builder_add(&available, "s", name);
        g_variant_unref(entry);
    }
    gboolean active_listed = FALSE;
    GVariant *available_value = g_variant_builder_end(&available);
    GVariantIter iter;
    const gchar *name = NULL;
    g_variant_iter_init(&iter, available_value);
    while (g_variant_iter_next(&iter, "&s", &name))
        if (g_strcmp0(name, active) == 0) active_listed = TRUE;
    if (!active_listed) {
        g_variant_unref(available_value);
        g_variant_unref(profiles);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
            "Active power profile is not present in the advertised profile list");
        return NULL;
    }

    GVariantBuilder status;
    g_variant_builder_init(&status, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&status, "{sv}", "provider-available",
                          g_variant_new_boolean(TRUE));
    g_variant_builder_add(&status, "{sv}", "provider-state",
                          g_variant_new_string("fresh"));
    g_variant_builder_add(&status, "{sv}", "active-profile",
                          g_variant_new_string(active));
    g_variant_builder_add(&status, "{sv}", "available-profiles",
                          available_value);
    const gchar *degraded = NULL;
    if (g_variant_lookup(properties, "PerformanceDegraded", "&s", &degraded)
        && strlen(degraded) <= 256U && g_utf8_validate(degraded, -1, NULL))
        g_variant_builder_add(&status, "{sv}", "performance-degraded-reason",
                              g_variant_new_string(degraded));
    g_variant_unref(profiles);
    return g_variant_builder_end(&status);
}
