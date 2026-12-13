#include "maccontrold.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <sys/utsname.h>

#define MC_PLATFORM_FILE_LIMIT 4096U

static gchar *read_small_file(const gchar *path)
{
    if (!path) return NULL;
    int fd = open(path, O_RDONLY | O_NOCTTY);
    if (fd < 0) return NULL;
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    gchar buffer[MC_PLATFORM_FILE_LIMIT + 1U];
    gsize used = 0U;
    while (used < MC_PLATFORM_FILE_LIMIT) {
        ssize_t count = read(fd, buffer + used, MC_PLATFORM_FILE_LIMIT - used);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        used += (gsize)count;
    }
    gchar extra;
    ssize_t extra_count = read(fd, &extra, 1U);
    (void)close(fd);
    if (extra_count > 0 || used == 0U) return NULL;
    buffer[used] = '\0';
    if (!g_utf8_validate(buffer, (gssize)used, NULL)) return NULL;
    g_strstrip(buffer);
    return buffer[0] ? g_strdup(buffer) : NULL;
}

static gchar *sysfs_file(const struct mc_platform_roots *roots,
                         const gchar *relative)
{
    if (!roots || !roots->sysfs_root) return NULL;
    gchar *path = g_build_filename(roots->sysfs_root, relative, NULL);
    if (!path) return NULL;
    gchar *contents = read_small_file(path);
    g_free(path);
    return contents;
}

static gchar *proc_file(const struct mc_platform_roots *roots,
                        const gchar *relative)
{
    if (!roots || !roots->proc_root) return NULL;
    gchar *path = g_build_filename(roots->proc_root, relative, NULL);
    if (!path) return NULL;
    gchar *contents = read_small_file(path);
    g_free(path);
    return contents;
}

static gchar *os_name(const struct mc_platform_roots *roots)
{
    gchar *contents = read_small_file(roots ? roots->os_release_path : NULL);
    if (!contents) return NULL;
    gchar *result = NULL;
    gchar **lines = g_strsplit(contents, "\n", -1);
    for (guint i = 0; lines && lines[i]; i++) {
        if (!g_str_has_prefix(lines[i], "NAME=")) continue;
        gchar *value = g_strdup(lines[i] + strlen("NAME="));
        if (!value) break;
        g_strstrip(value);
        gsize length = strlen(value);
        if (length >= 2U && ((value[0] == '"' && value[length - 1U] == '"') ||
                             (value[0] == '\'' && value[length - 1U] == '\''))) {
            value[length - 1U] = '\0';
            memmove(value, value + 1, length - 1U);
        }
        if (value[0] && g_utf8_validate(value, -1, NULL)) result = value;
        else g_free(value);
        break;
    }
    g_strfreev(lines);
    g_free(contents);
    return result;
}

static gboolean memory_total_kib(const struct mc_platform_roots *roots,
                                 guint64 *result)
{
    gchar *contents = proc_file(roots, "meminfo");
    if (!contents) return FALSE;
    gboolean found = FALSE;
    gchar **lines = g_strsplit(contents, "\n", -1);
    for (guint i = 0; lines && lines[i]; i++) {
        if (!g_str_has_prefix(lines[i], "MemTotal:")) continue;
        const gchar *start = lines[i] + strlen("MemTotal:");
        while (g_ascii_isspace(*start)) start++;
        gchar *end = NULL;
        guint64 value = g_ascii_strtoull(start, &end, 10);
        if (end != start && value > 0U && g_str_has_prefix(end, " kB")) {
            *result = value;
            found = TRUE;
        }
        break;
    }
    g_strfreev(lines);
    g_free(contents);
    return found;
}

GVariant *mc_platform_capabilities(const struct mc_platform_roots *roots)
{
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE("as"));
    gchar *manufacturer = sysfs_file(roots, "class/dmi/id/sys_vendor");
    gchar *product = sysfs_file(roots, "class/dmi/id/product_name");
    if (manufacturer || product)
        g_variant_builder_add(&builder, "s", "platform.dmi");
    gchar *cpus = sysfs_file(roots, "devices/system/cpu/present");
    if (cpus)
        g_variant_builder_add(&builder, "s", "platform.cpu-topology");
    guint64 memory = 0U;
    if (memory_total_kib(roots, &memory))
        g_variant_builder_add(&builder, "s", "platform.memory");
    g_free(manufacturer);
    g_free(product);
    g_free(cpus);
    return g_variant_builder_end(&builder);
}

GVariant *mc_platform_properties(const struct mc_platform_roots *roots)
{
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE("a{sv}"));
    const struct {
        const gchar *key;
        const gchar *relative;
    } dmi[] = {
        {"manufacturer", "class/dmi/id/sys_vendor"},
        {"product-name", "class/dmi/id/product_name"},
        {"product-version", "class/dmi/id/product_version"}
    };
    for (guint i = 0; i < G_N_ELEMENTS(dmi); i++) {
        gchar *value = sysfs_file(roots, dmi[i].relative);
        if (value) {
            g_variant_builder_add(&builder, "{sv}", dmi[i].key,
                                  g_variant_new_string(value));
            g_free(value);
        }
    }
    gchar *cpu_present = sysfs_file(roots, "devices/system/cpu/present");
    if (cpu_present) {
        g_variant_builder_add(&builder, "{sv}", "cpu-present",
                              g_variant_new_string(cpu_present));
        g_free(cpu_present);
    }
    gchar *name = os_name(roots);
    if (name) {
        g_variant_builder_add(&builder, "{sv}", "os-name",
                              g_variant_new_string(name));
        g_free(name);
    }
    gchar *kernel = proc_file(roots, "sys/kernel/osrelease");
    if (kernel) {
        g_variant_builder_add(&builder, "{sv}", "kernel-release",
                              g_variant_new_string(kernel));
        g_free(kernel);
    } else {
        struct utsname info;
        if (uname(&info) == 0)
            g_variant_builder_add(&builder, "{sv}", "kernel-release",
                                  g_variant_new_string(info.release));
    }
    guint64 memory = 0U;
    if (memory_total_kib(roots, &memory))
        g_variant_builder_add(&builder, "{sv}", "memory-total-kib",
                              g_variant_new_uint64(memory));
    return g_variant_builder_end(&builder);
}
