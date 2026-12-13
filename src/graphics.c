#include "maccontrold.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#define MC_GRAPHICS_ATTRIBUTE_LIMIT 128U
#define MC_GRAPHICS_CARD_LIMIT 64U

static gchar *read_attribute(const struct mc_platform_roots *roots,
                             const gchar *relative)
{
    if (!roots || !roots->sysfs_root || !relative) return NULL;
    gchar *path = g_build_filename(roots->sysfs_root, relative, NULL);
    int fd = open(path, O_RDONLY | O_NOCTTY);
    g_free(path);
    if (fd < 0) return NULL;
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    gchar buffer[MC_GRAPHICS_ATTRIBUTE_LIMIT + 1U];
    gsize used = 0U;
    while (used < MC_GRAPHICS_ATTRIBUTE_LIMIT) {
        ssize_t count = read(fd, buffer + used,
                             MC_GRAPHICS_ATTRIBUTE_LIMIT - used);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        used += (gsize)count;
    }
    gchar extra = '\0';
    ssize_t extra_count = read(fd, &extra, 1U);
    (void)close(fd);
    if (used == 0U || extra_count > 0 ||
        !g_utf8_validate(buffer, (gssize)used, NULL)) return NULL;
    buffer[used] = '\0';
    g_strstrip(buffer);
    return buffer[0] ? g_strdup(buffer) : NULL;
}

static gboolean parse_card_index(const gchar *name, guint *index)
{
    if (!name || !g_str_has_prefix(name, "card") || !name[4]) return FALSE;
    guint value = 0U;
    for (const gchar *p = name + 4; *p; p++) {
        if (!g_ascii_isdigit(*p)) return FALSE;
        guint digit = (guint)(*p - '0');
        if (value > (G_MAXUINT - digit) / 10U) return FALSE;
        value = value * 10U + digit;
    }
    if (value >= MC_GRAPHICS_CARD_LIMIT) return FALSE;
    *index = value;
    return TRUE;
}

static gboolean pci_id(const gchar *value, guint16 *result)
{
    if (!value || strlen(value) != 6U || value[0] != '0' ||
        (value[1] != 'x' && value[1] != 'X')) return FALSE;
    guint parsed = 0U;
    for (guint i = 2U; i < 6U; i++) {
        if (!g_ascii_isxdigit(value[i])) return FALSE;
        parsed = (parsed << 4U) | (guint)g_ascii_xdigit_value(value[i]);
    }
    *result = (guint16)parsed;
    return TRUE;
}

static void add_id_property(GVariantBuilder *properties,
                            const gchar *key, const gchar *value)
{
    guint16 id = 0U;
    if (pci_id(value, &id))
        g_variant_builder_add(properties, "{sv}", key,
                              g_variant_new_uint16(id));
}

GVariant *mc_graphics_devices(const struct mc_platform_roots *roots)
{
    GVariantBuilder devices;
    g_variant_builder_init(&devices, G_VARIANT_TYPE("a(sa{sv})"));
    if (!roots || !roots->sysfs_root) return g_variant_builder_end(&devices);

    gchar *drm_path = g_build_filename(roots->sysfs_root, "class/drm", NULL);
    GDir *directory = g_dir_open(drm_path, 0, NULL);
    g_free(drm_path);
    if (!directory) return g_variant_builder_end(&devices);

    guint included = 0U;
    const gchar *name = NULL;
    while (included < MC_GRAPHICS_CARD_LIMIT &&
           (name = g_dir_read_name(directory)) != NULL) {
        guint index = 0U;
        if (!parse_card_index(name, &index)) continue;
        gchar *device_relative = g_strdup_printf("class/drm/%s/device", name);
        gchar *device_path = g_build_filename(roots->sysfs_root,
                                              device_relative, NULL);
        gboolean device_exists = g_file_test(device_path, G_FILE_TEST_EXISTS);
        g_free(device_path);
        if (!device_exists) {
            g_free(device_relative);
            continue;
        }

        gchar *runtime_relative = g_strdup_printf(
            "%s/power/runtime_status", device_relative);
        gchar *runtime_status = read_attribute(roots, runtime_relative);
        g_free(runtime_relative);
        const gchar *runtime_state = "unknown";
        if (g_strcmp0(runtime_status, "active") == 0)
            runtime_state = "active";
        else if (g_strcmp0(runtime_status, "suspended") == 0)
            runtime_state = "suspended";
        else if (g_strcmp0(runtime_status, "suspending") == 0)
            runtime_state = "suspending";
        else if (g_strcmp0(runtime_status, "resuming") == 0)
            runtime_state = "resuming";
        else if (g_strcmp0(runtime_status, "unsupported") == 0)
            runtime_state = "unsupported";

        GVariantBuilder properties;
        g_variant_builder_init(&properties, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&properties, "{sv}", "runtime-state",
                              g_variant_new_string(runtime_state));
        g_variant_builder_add(&properties, "{sv}", "telemetry-state",
                              g_variant_new_string("not-probed"));
        if (g_strcmp0(runtime_state, "suspended") == 0) {
            g_variant_builder_add(&properties, "{sv}", "gpu-identity-state",
                g_variant_new_string("not-read-while-suspended"));
        } else if (g_strcmp0(runtime_state, "active") == 0 ||
                   g_strcmp0(runtime_state, "unsupported") == 0) {
            gchar *vendor_relative = g_strdup_printf("%s/vendor",
                                                       device_relative);
            gchar *device_id_relative = g_strdup_printf("%s/device",
                                                          device_relative);
            gchar *vendor = read_attribute(roots, vendor_relative);
            gchar *device_id = read_attribute(roots, device_id_relative);
            guint16 parsed_id = 0U;
            gboolean identity_available = pci_id(vendor, &parsed_id) &&
                pci_id(device_id, &parsed_id);
            add_id_property(&properties, "pci-vendor-id", vendor);
            add_id_property(&properties, "pci-device-id", device_id);
            gchar *boot_vga_relative = g_strdup_printf("%s/boot_vga",
                                                        device_relative);
            gchar *boot_vga = read_attribute(roots, boot_vga_relative);
            if (g_strcmp0(boot_vga, "0") == 0 ||
                g_strcmp0(boot_vga, "1") == 0)
                g_variant_builder_add(&properties, "{sv}", "boot-vga",
                    g_variant_new_boolean(g_strcmp0(boot_vga, "1") == 0));
            g_variant_builder_add(&properties, "{sv}", "gpu-identity-state",
                g_variant_new_string(identity_available ? "available"
                                                        : "unavailable"));
            g_free(boot_vga);
            g_free(boot_vga_relative);
            g_free(vendor);
            g_free(device_id);
            g_free(vendor_relative);
            g_free(device_id_relative);
        } else {
            g_variant_builder_add(&properties, "{sv}", "gpu-identity-state",
                g_variant_new_string("not-read-runtime-state-unknown"));
        }
        gchar *stable_id = g_strdup_printf("drm:card%u", index);
        g_variant_builder_add(&devices, "(s@a{sv})", stable_id,
                              g_variant_builder_end(&properties));
        g_free(stable_id);
        g_free(runtime_status);
        g_free(device_relative);
        included++;
    }
    g_dir_close(directory);
    return g_variant_builder_end(&devices);
}
