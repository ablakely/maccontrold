#include "maccontrold.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#define MC_BATTERY_SCAN_LIMIT 32U
#define MC_BATTERY_THRESHOLD_LIMIT 16U

static gchar *read_battery_value(const gchar *directory, const gchar *name,
                                 gsize limit)
{
    gchar *path = g_build_filename(directory, name, NULL);
    if (!path) return NULL;
    int fd = open(path, O_RDONLY | O_NOCTTY);
    g_free(path);
    if (fd < 0) return NULL;
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    gchar buffer[257];
    if (limit >= sizeof(buffer)) {
        (void)close(fd);
        return NULL;
    }
    gsize used = 0U;
    gboolean failed = FALSE;
    while (used < limit) {
        ssize_t count = read(fd, buffer + used, limit - used);
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) {
            failed = TRUE;
            break;
        }
        if (count == 0) break;
        used += (gsize)count;
    }
    gchar extra = '\0';
    ssize_t extra_count;
    do {
        extra_count = read(fd, &extra, 1U);
    } while (extra_count < 0 && errno == EINTR);
    (void)close(fd);
    if (failed || extra_count != 0 || used == 0U ||
        !g_utf8_validate(buffer, (gssize)used, NULL)) return NULL;
    buffer[used] = '\0';
    g_strstrip(buffer);
    return buffer[0] ? g_strdup(buffer) : NULL;
}

static gboolean read_threshold(const gchar *directory, const gchar *name,
                               guint64 *value)
{
    gchar *text = read_battery_value(directory, name, 64U);
    if (!text) return FALSE;
    if (*text == '-' || *text == '+') {
        g_free(text);
        return FALSE;
    }
    errno = 0;
    gchar *end = NULL;
    guint64 parsed = g_ascii_strtoull(text, &end, 10);
    gboolean valid = errno == 0 && end != text && *end == '\0' &&
                     parsed <= 100U;
    g_free(text);
    if (!valid) return FALSE;
    *value = parsed;
    return TRUE;
}

static gboolean safe_supply_name(const gchar *name)
{
    return name && *name && strlen(name) <= 128U &&
        g_utf8_validate(name, -1, NULL) && !strchr(name, '/') &&
        g_strcmp0(name, ".") != 0 && g_strcmp0(name, "..") != 0;
}

GVariant *mc_battery_threshold_status(const struct mc_platform_roots *roots,
                                      GVariant **capabilities)
{
    GVariantBuilder supplies;
    GVariantBuilder caps;
    g_variant_builder_init(&supplies, G_VARIANT_TYPE("a(sa{sv})"));
    g_variant_builder_init(&caps, G_VARIANT_TYPE("as"));
    guint scanned = 0U, added = 0U;
    if (roots && roots->sysfs_root) {
        gchar *root = g_build_filename(roots->sysfs_root,
                                       "class/power_supply", NULL);
        GDir *directory = root ? g_dir_open(root, 0, NULL) : NULL;
        if (directory) {
            const gchar *name = NULL;
            while (scanned++ < MC_BATTERY_SCAN_LIMIT &&
                   (name = g_dir_read_name(directory)) != NULL) {
                if (!safe_supply_name(name)) continue;
                gchar *path = g_build_filename(root, name, NULL);
                gchar *type = path
                    ? read_battery_value(path, "type", 64U) : NULL;
                if (!type || g_strcmp0(type, "Battery") != 0) {
                    g_free(type);
                    g_free(path);
                    continue;
                }
                guint64 start = 0U, end = 0U;
                gboolean has_start = read_threshold(path,
                    "charge_control_start_threshold", &start);
                gboolean has_end = read_threshold(path,
                    "charge_control_end_threshold", &end);
                if (has_start && has_end && start > end) {
                    has_start = FALSE;
                    has_end = FALSE;
                }
                if ((has_start || has_end) &&
                    added < MC_BATTERY_THRESHOLD_LIMIT) {
                    GVariantBuilder properties;
                    g_variant_builder_init(&properties,
                                           G_VARIANT_TYPE("a{sv}"));
                    g_variant_builder_add(&properties, "{sv}", "provider",
                        g_variant_new_string("linux-power-supply-sysfs"));
                    if (has_start)
                        g_variant_builder_add(&properties, "{sv}",
                            "charge-start-threshold-percent",
                            g_variant_new_uint64(start));
                    if (has_end)
                        g_variant_builder_add(&properties, "{sv}",
                            "charge-end-threshold-percent",
                            g_variant_new_uint64(end));
                    g_variant_builder_add(&supplies, "(s@a{sv})", name,
                        g_variant_builder_end(&properties));
                    added++;
                }
                g_free(type);
                g_free(path);
            }
            g_dir_close(directory);
        }
        g_free(root);
    }
    if (added > 0U)
        g_variant_builder_add(&caps, "s", "battery.charge-threshold-read");
    if (capabilities) *capabilities = g_variant_builder_end(&caps);
    else g_variant_builder_clear(&caps);
    return g_variant_builder_end(&supplies);
}
