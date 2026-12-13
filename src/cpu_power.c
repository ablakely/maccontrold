#include "maccontrold.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#define MC_CPU_POLICY_LIMIT 32U
#define MC_RAPL_PACKAGE_LIMIT 32U
#define MC_CPU_THROTTLE_LIMIT 256U
#define MC_CPU_TEXT_LIMIT 4096U
#define MC_CPU_NUMBER_LIMIT 1000000000000ULL

static gchar *read_value(const gchar *directory, const gchar *name,
                         gsize limit)
{
    gchar *path = g_build_filename(directory, name, NULL);
    if (!path) return NULL;
    int fd = open(path, O_RDONLY | O_NOCTTY);
    g_free(path);
    if (fd < 0) return NULL;
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    gchar *buffer = g_try_malloc(limit + 1U);
    if (!buffer) {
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
        !g_utf8_validate(buffer, (gssize)used, NULL)) {
        g_free(buffer);
        return NULL;
    }
    buffer[used] = '\0';
    g_strstrip(buffer);
    if (!buffer[0]) {
        g_free(buffer);
        return NULL;
    }
    return buffer;
}

static gboolean read_number(const gchar *directory, const gchar *name,
                            guint64 *number)
{
    gchar *text = read_value(directory, name, 64U);
    if (!text) return FALSE;
    if (*text == '-' || *text == '+') {
        g_free(text);
        return FALSE;
    }
    errno = 0;
    gchar *end = NULL;
    guint64 parsed = g_ascii_strtoull(text, &end, 10);
    gboolean valid = errno == 0 && end != text && *end == '\0' &&
                     parsed <= MC_CPU_NUMBER_LIMIT;
    g_free(text);
    if (!valid) return FALSE;
    *number = parsed;
    return TRUE;
}

static gboolean read_counter(const gchar *directory, const gchar *name,
                             guint64 *number)
{
    gchar *text = read_value(directory, name, 64U);
    if (!text) return FALSE;
    if (*text == '-' || *text == '+') {
        g_free(text);
        return FALSE;
    }
    errno = 0;
    gchar *end = NULL;
    guint64 parsed = g_ascii_strtoull(text, &end, 10);
    gboolean valid = errno == 0 && end != text && *end == '\0';
    g_free(text);
    if (!valid) return FALSE;
    *number = parsed;
    return TRUE;
}

static gboolean scan_cpu_throttle(const struct mc_platform_roots *roots,
                                  GVariantBuilder *items)
{
    gboolean found = FALSE;
    for (guint cpu = 0U; cpu < MC_CPU_THROTTLE_LIMIT; cpu++) {
        gchar *cpu_name = g_strdup_printf("cpu%u", cpu);
        gchar *cpu_path = cpu_name ? g_build_filename(roots->sysfs_root,
            "devices/system/cpu", cpu_name, NULL) : NULL;
        gchar *throttle_path = cpu_path
            ? g_build_filename(cpu_path, "thermal_throttle", NULL) : NULL;
        if (!throttle_path || !g_file_test(throttle_path,
                                           G_FILE_TEST_IS_DIR)) {
            g_free(throttle_path);
            g_free(cpu_path);
            g_free(cpu_name);
            continue;
        }
        GVariantBuilder properties;
        g_variant_builder_init(&properties, G_VARIANT_TYPE("a{sv}"));
        gboolean has_value = FALSE;
        const struct {
            const gchar *file;
            const gchar *key;
        } counters[] = {
            { "core_throttle_count", "core-throttle-count" },
            { "package_throttle_count", "package-throttle-count" },
            { "core_throttle_total_time_ms", "core-throttle-total-time-ms" },
            { "package_throttle_total_time_ms",
              "package-throttle-total-time-ms" },
            { "core_throttle_max_time_ms", "core-throttle-max-time-ms" },
            { "package_throttle_max_time_ms", "package-throttle-max-time-ms" }
        };
        guint64 value = 0U;
        for (gsize i = 0U; i < G_N_ELEMENTS(counters); i++) {
            if (!read_counter(throttle_path, counters[i].file, &value))
                continue;
            g_variant_builder_add(&properties, "{sv}", counters[i].key,
                                  g_variant_new_uint64(value));
            has_value = TRUE;
        }
        gchar *topology = g_build_filename(cpu_path, "topology", NULL);
        if (topology && read_number(topology, "physical_package_id", &value)) {
            g_variant_builder_add(&properties, "{sv}", "physical-package-id",
                                  g_variant_new_uint64(value));
        }
        g_free(topology);
        if (has_value) {
            g_variant_builder_add(items, "(s@a{sv})", cpu_name,
                                  g_variant_builder_end(&properties));
            found = TRUE;
        } else {
            g_variant_builder_clear(&properties);
        }
        g_free(throttle_path);
        g_free(cpu_path);
        g_free(cpu_name);
    }
    return found;
}

static gboolean safe_name(const gchar *name)
{
    return name && *name && strlen(name) <= 128U &&
        g_utf8_validate(name, -1, NULL) && !strchr(name, '/') &&
        g_strcmp0(name, ".") != 0 && g_strcmp0(name, "..") != 0;
}

static void add_cpu_policy(const gchar *path, const gchar *name,
                           GVariantBuilder *items,
                           gboolean *has_frequency, gboolean *has_epp)
{
    GVariantBuilder props;
    g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
    guint64 value = 0U;
    if (read_number(path, "scaling_cur_freq", &value) && value > 0U)
        g_variant_builder_add(&props, "{sv}", "driver-reported-current-khz",
                              g_variant_new_uint64(value));
    if (read_number(path, "scaling_min_freq", &value) && value > 0U)
        g_variant_builder_add(&props, "{sv}", "policy-minimum-khz",
                              g_variant_new_uint64(value));
    if (read_number(path, "scaling_max_freq", &value) && value > 0U)
        g_variant_builder_add(&props, "{sv}", "policy-maximum-khz",
                              g_variant_new_uint64(value));
    gboolean has_policy = FALSE;
    const gchar *fields[][2] = {
        { "scaling_driver", "driver" },
        { "scaling_governor", "governor" },
        { "scaling_available_governors", "available-governors" },
        { "energy_performance_preference", "energy-preference" },
        { "energy_performance_available_preferences",
          "available-energy-preferences" }
    };
    for (gsize i = 0; i < G_N_ELEMENTS(fields); i++) {
        gchar *text = read_value(path, fields[i][0], MC_CPU_TEXT_LIMIT);
        if (!text) continue;
        g_variant_builder_add(&props, "{sv}", fields[i][1],
                              g_variant_new_string(text));
        if (i < 3U) has_policy = TRUE;
        if (i == 3U) *has_epp = TRUE;
        g_free(text);
    }
    if (has_policy) {
        gchar *id = g_strdup_printf("cpu-policy:%s", name);
        g_variant_builder_add(items, "(s@a{sv})", id,
                              g_variant_builder_end(&props));
        g_free(id);
        *has_frequency = TRUE;
    } else {
        g_variant_builder_clear(&props);
    }
}

static void scan_cpu_policies(const struct mc_platform_roots *roots,
                              GVariantBuilder *items,
                              gboolean *has_frequency,
                              gboolean *has_epp)
{
    gchar *root = g_build_filename(roots->sysfs_root,
        "devices/system/cpu/cpufreq", NULL);
    GDir *directory = root ? g_dir_open(root, 0, NULL) : NULL;
    guint scanned = 0U;
    if (directory) {
        const gchar *name = NULL;
        while (scanned++ < MC_CPU_POLICY_LIMIT &&
               (name = g_dir_read_name(directory)) != NULL) {
            if (!g_str_has_prefix(name, "policy") || !safe_name(name)) continue;
            gchar *path = g_build_filename(root, name, NULL);
            if (path) add_cpu_policy(path, name, items, has_frequency, has_epp);
            g_free(path);
        }
        g_dir_close(directory);
    } else {
        gchar *path = g_build_filename(roots->sysfs_root,
            "devices/system/cpu/cpu0/cpufreq", NULL);
        if (path)
            add_cpu_policy(path, "cpu0", items, has_frequency, has_epp);
        g_free(path);
    }
    g_free(root);
}

static void scan_rapl(const struct mc_platform_roots *roots,
                      GVariantBuilder *items, gboolean *found)
{
    gchar *root = g_build_filename(roots->sysfs_root, "class/powercap", NULL);
    GDir *directory = root ? g_dir_open(root, 0, NULL) : NULL;
    guint scanned = 0U, added = 0U;
    if (directory) {
        const gchar *name = NULL;
        while (scanned++ < MC_RAPL_PACKAGE_LIMIT &&
               (name = g_dir_read_name(directory)) != NULL) {
            if ((!g_str_has_prefix(name, "intel-rapl:") &&
                 !g_str_has_prefix(name, "amd-rapl:")) ||
                !safe_name(name)) continue;
            gchar *path = g_build_filename(root, name, NULL);
            gchar *package = path ? read_value(path, "name", 128U) : NULL;
            gchar *energy_path = path
                ? g_build_filename(path, "energy_uj", NULL) : NULL;
            guint64 energy_range = 0U;
            gboolean energy = energy_path &&
                g_file_test(energy_path, G_FILE_TEST_EXISTS) &&
                read_number(path, "max_energy_range_uj", &energy_range) &&
                energy_range > 0U;
            g_free(energy_path);
            gboolean constraint = FALSE;
            guint64 limit = 0U, ceiling = 0U;
            if (path) {
                for (guint i = 0U; i < 16U; i++) {
                    gchar *limit_name = g_strdup_printf(
                        "constraint_%u_power_limit_uw", i);
                    gchar *max_name = g_strdup_printf(
                        "constraint_%u_max_power_uw", i);
                    if (limit_name && max_name &&
                        read_number(path, limit_name, &limit) &&
                        read_number(path, max_name, &ceiling) &&
                        limit > 0U && ceiling >= limit) constraint = TRUE;
                    g_free(limit_name);
                    g_free(max_name);
                }
            }
            if (path && package && (energy || constraint) && added < 16U) {
                GVariantBuilder props;
                g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
                g_variant_builder_add(&props, "{sv}", "package-name",
                                      g_variant_new_string(package));
                g_variant_builder_add(&props, "{sv}", "energy-counter-present",
                                      g_variant_new_boolean(energy));
                g_variant_builder_add(&props, "{sv}", "power-limit-constraints-present",
                                      g_variant_new_boolean(constraint));
                gchar *id = g_strdup_printf("rapl:%s", name);
                g_variant_builder_add(items, "(s@a{sv})", id,
                                      g_variant_builder_end(&props));
                g_free(id);
                added++;
                *found = TRUE;
            }
            g_free(package);
            g_free(path);
        }
        g_dir_close(directory);
    }
    g_free(root);
}

GVariant *mc_cpu_power_status(const struct mc_platform_roots *roots,
                              GVariant **capabilities)
{
    GVariantBuilder status;
    GVariantBuilder cpu_items;
    GVariantBuilder rapl_items;
    GVariantBuilder throttle_items;
    GVariantBuilder caps;
    g_variant_builder_init(&status, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_init(&cpu_items, G_VARIANT_TYPE("a(sa{sv})"));
    g_variant_builder_init(&rapl_items, G_VARIANT_TYPE("a(sa{sv})"));
    g_variant_builder_init(&throttle_items, G_VARIANT_TYPE("a(sa{sv})"));
    g_variant_builder_init(&caps, G_VARIANT_TYPE("as"));
    gboolean has_frequency = FALSE, has_epp = FALSE, has_rapl = FALSE;
    gboolean has_throttle = FALSE;
    if (roots && roots->sysfs_root) {
        scan_cpu_policies(roots, &cpu_items, &has_frequency, &has_epp);
        scan_rapl(roots, &rapl_items, &has_rapl);
        has_throttle = scan_cpu_throttle(roots, &throttle_items);
    }
    g_variant_builder_add(&status, "{sv}", "cpu-policies",
                          g_variant_builder_end(&cpu_items));
    g_variant_builder_add(&status, "{sv}", "rapl-packages",
                          g_variant_builder_end(&rapl_items));
    g_variant_builder_add(&status, "{sv}", "thermal-throttle-observations",
                          g_variant_builder_end(&throttle_items));
    g_variant_builder_add(&status, "{sv}", "provider-available",
                          g_variant_new_boolean(has_frequency || has_rapl ||
                                                has_throttle));
    if (has_frequency)
        g_variant_builder_add(&caps, "s", "cpu.frequency-policy-read");
    if (has_epp)
        g_variant_builder_add(&caps, "s", "cpu.energy-preference-read");
    if (has_rapl)
        g_variant_builder_add(&caps, "s", "cpu.rapl-read");
    if (has_throttle)
        g_variant_builder_add(&caps, "s", "cpu.thermal-throttle-read");
    if (capabilities) *capabilities = g_variant_builder_end(&caps);
    else g_variant_builder_clear(&caps);
    return g_variant_builder_end(&status);
}
