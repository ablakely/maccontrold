#ifndef MACCONTROLD_H
#define MACCONTROLD_H

#include <gio/gio.h>

#define MACCONTROLD_BUS_NAME "org.maccontrol.Maccontrold1"
#define MACCONTROLD_OBJECT_PATH "/org/maccontrol/Maccontrold1"
#define MACCONTROLD_INTERFACE "org.maccontrol.Maccontrold1"
#define MACCONTROLD_VERSION "0.1.0"
#define MACCONTROLD_API_MAJOR "1"

struct mc_platform_roots {
    const gchar *sysfs_root;
    const gchar *proc_root;
    const gchar *os_release_path;
};

struct mc_service;
struct mc_service_options {
    gint64 platform_snapshot_max_age_us;
    guint platform_refresh_interval_ms;
};

/* Provider observations use GLib monotonic microseconds, never wall-clock
 * time. The observation owns a reference to its immutable value. */
struct mc_observation;
enum mc_observation_state {
    MC_OBSERVATION_UNAVAILABLE,
    MC_OBSERVATION_FRESH,
    MC_OBSERVATION_STALE
};

struct mc_observation *mc_observation_new(gint64 max_age_us);
void mc_observation_free(struct mc_observation *observation);
gboolean mc_observation_update(struct mc_observation *observation,
                               GVariant *value, /* consumes one reference */
                               gint64 observed_monotonic_us);
enum mc_observation_state mc_observation_read(
    const struct mc_observation *observation, gint64 now_monotonic_us,
    GVariant **value, gint64 *age_us);

GVariant *mc_platform_capabilities(const struct mc_platform_roots *roots);
GVariant *mc_platform_properties(const struct mc_platform_roots *roots);
GVariant *mc_graphics_devices(const struct mc_platform_roots *roots);
GVariant *mc_switcheroo_devices(GVariant *properties, GError **error);
GVariant *mc_upower_status(GVariant *upower_properties,
                           GVariant *device_properties, GError **error);
GVariant *mc_display_status(const struct mc_platform_roots *roots,
                            GVariant **capabilities);
GVariant *mc_power_profiles_status(GVariant *properties, GError **error);
GVariant *mc_cpu_power_status(const struct mc_platform_roots *roots,
                              GVariant **capabilities);
GVariant *mc_battery_threshold_status(const struct mc_platform_roots *roots,
                                      GVariant **capabilities);
GVariant *mc_policy_services_status(GVariant *systemd_units, GError **error);

struct mc_service *mc_service_register(GDBusConnection *connection,
    const struct mc_platform_roots *roots, GError **error);
struct mc_service *mc_service_register_with_options(
    GDBusConnection *connection, const struct mc_platform_roots *roots,
    const struct mc_service_options *options, GError **error);
void mc_service_unregister(struct mc_service *service);
const gchar *mc_service_introspection_xml(void);

#endif
