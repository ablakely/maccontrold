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

GVariant *mc_platform_capabilities(const struct mc_platform_roots *roots);
GVariant *mc_platform_properties(const struct mc_platform_roots *roots);

struct mc_service *mc_service_register(GDBusConnection *connection,
    const struct mc_platform_roots *roots, GError **error);
void mc_service_unregister(struct mc_service *service);
const gchar *mc_service_introspection_xml(void);

#endif
