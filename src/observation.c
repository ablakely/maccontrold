#include "maccontrold.h"

struct mc_observation {
    GVariant *value;
    gint64 observed_monotonic_us;
    gint64 max_age_us;
};

struct mc_observation *mc_observation_new(gint64 max_age_us)
{
    if (max_age_us <= 0) return NULL;
    struct mc_observation *observation = g_try_new0(struct mc_observation, 1);
    if (observation) observation->max_age_us = max_age_us;
    return observation;
}

void mc_observation_free(struct mc_observation *observation)
{
    if (!observation) return;
    g_clear_pointer(&observation->value, g_variant_unref);
    g_free(observation);
}

gboolean mc_observation_update(struct mc_observation *observation,
                               GVariant *value,
                               gint64 observed_monotonic_us)
{
    if (!value) return FALSE;
    GVariant *owned = g_variant_ref_sink(value);
    if (!observation || observed_monotonic_us <= 0 ||
        (observation->value &&
         observed_monotonic_us <= observation->observed_monotonic_us))
    {
        g_variant_unref(owned);
        return FALSE;
    }
    g_clear_pointer(&observation->value, g_variant_unref);
    observation->value = owned;
    observation->observed_monotonic_us = observed_monotonic_us;
    return TRUE;
}

enum mc_observation_state mc_observation_read(
    const struct mc_observation *observation, gint64 now_monotonic_us,
    GVariant **value, gint64 *age_us)
{
    if (value) *value = NULL;
    if (age_us) *age_us = -1;
    if (!observation || !observation->value || now_monotonic_us <= 0 ||
        now_monotonic_us < observation->observed_monotonic_us)
        return MC_OBSERVATION_UNAVAILABLE;

    gint64 age = now_monotonic_us - observation->observed_monotonic_us;
    if (age_us) *age_us = age;
    if (age > observation->max_age_us) return MC_OBSERVATION_STALE;
    if (value) *value = g_variant_ref(observation->value);
    return MC_OBSERVATION_FRESH;
}
