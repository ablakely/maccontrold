#include "maccontrold.h"

#include <string.h>

#define MC_SYSTEMD_UNIT_LIMIT 4096U
#define MC_SYSTEMD_REPLY_LIMIT (4U * 1024U * 1024U)

static const gchar *const policy_units[] = {
    "auto-cpufreq.service",
    "cpupower.service",
    "laptop-mode.service",
    "power-profiles-daemon.service",
    "system76-power.service",
    "tlp.service",
    "tuned.service"
};

static gboolean known_policy_unit(const gchar *name)
{
    for (gsize i = 0; i < G_N_ELEMENTS(policy_units); i++)
        if (g_strcmp0(name, policy_units[i]) == 0) return TRUE;
    return FALSE;
}

GVariant *mc_policy_services_status(GVariant *systemd_units, GError **error)
{
    if (!systemd_units || !g_variant_is_of_type(systemd_units,
            G_VARIANT_TYPE("a(ssssssouso)"))) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "systemd ListUnits reply has an invalid type");
        return NULL;
    }
    if (g_variant_get_size(systemd_units) > MC_SYSTEMD_REPLY_LIMIT ||
        g_variant_n_children(systemd_units) > MC_SYSTEMD_UNIT_LIMIT) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "systemd ListUnits reply exceeds its bound");
        return NULL;
    }

    GVariantBuilder observed;
    GVariantBuilder possible;
    g_variant_builder_init(&observed, G_VARIANT_TYPE("a(sa{sv})"));
    g_variant_builder_init(&possible, G_VARIANT_TYPE("as"));
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal,
                                             g_free, NULL);
    for (gsize i = 0; i < g_variant_n_children(systemd_units); i++) {
        GVariant *unit = g_variant_get_child_value(systemd_units, i);
        const gchar *name = NULL, *description = NULL, *load = NULL;
        const gchar *active = NULL, *sub = NULL, *following = NULL;
        const gchar *job_type = NULL;
        const gchar *job_path = NULL;
        const gchar *unit_path = NULL;
        guint32 job_id = 0U;
        g_variant_get(unit, "(&s&s&s&s&s&s&ou&s&o)", &name,
                      &description, &load, &active, &sub, &following,
                      &unit_path, &job_id, &job_type, &job_path);
        (void)description;
        (void)following;
        (void)unit_path;
        (void)job_id;
        (void)job_type;
        (void)job_path;
        /* The tuple contains all manager fields; only validated names and
         * state strings enter the read-only diagnostic snapshot. */
        gboolean valid = name && strlen(name) <= 128U &&
            g_utf8_validate(name, -1, NULL) && load && strlen(load) <= 32U &&
            active && strlen(active) <= 32U && sub && strlen(sub) <= 32U;
        if (valid && known_policy_unit(name) &&
            !g_hash_table_contains(seen, name)) {
            g_hash_table_add(seen, g_strdup(name));
            GVariantBuilder properties;
            g_variant_builder_init(&properties, G_VARIANT_TYPE("a{sv}"));
            g_variant_builder_add(&properties, "{sv}", "load-state",
                                  g_variant_new_string(load));
            g_variant_builder_add(&properties, "{sv}", "active-state",
                                  g_variant_new_string(active));
            g_variant_builder_add(&properties, "{sv}", "sub-state",
                                  g_variant_new_string(sub));
            g_variant_builder_add(&observed, "(s@a{sv})", name,
                                  g_variant_builder_end(&properties));
            if (g_strcmp0(active, "active") == 0 ||
                g_strcmp0(active, "activating") == 0)
                g_variant_builder_add(&possible, "s", name);
        }
        g_variant_unref(unit);
    }
    g_hash_table_unref(seen);

    GVariantBuilder status;
    g_variant_builder_init(&status, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&status, "{sv}", "provider-available",
                          g_variant_new_boolean(TRUE));
    g_variant_builder_add(&status, "{sv}", "provider-state",
                          g_variant_new_string("fresh"));
    g_variant_builder_add(&status, "{sv}", "coverage",
                          g_variant_new_string("known-systemd-units-only"));
    g_variant_builder_add(&status, "{sv}", "owner-attribution",
                          g_variant_new_string("not-provided-by-systemd"));
    g_variant_builder_add(&status, "{sv}", "observed-policy-services",
                          g_variant_builder_end(&observed));
    g_variant_builder_add(&status, "{sv}", "possible-policy-conflicts",
                          g_variant_builder_end(&possible));
    return g_variant_builder_end(&status);
}
