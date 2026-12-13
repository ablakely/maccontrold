#include "maccontrold.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#define MC_DISPLAY_NAME_LIMIT 128U
#define MC_DISPLAY_SCAN_LIMIT 128U
#define MC_DISPLAY_DEVICE_LIMIT 16U
#define MC_DISPLAY_NUMBER_LIMIT 1000000000ULL

static gchar *read_attribute(const gchar *path)
{
    int fd = open(path, O_RDONLY | O_NOCTTY);
    if (fd < 0) return NULL;
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    gchar buffer[65];
    gsize used = 0U;
    gboolean failed = FALSE;
    while (used < sizeof(buffer) - 1U) {
        ssize_t count = read(fd, buffer + used, sizeof(buffer) - 1U - used);
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) {
            failed = TRUE;
            break;
        }
        if (count == 0) break;
        used += (gsize)count;
    }
    gchar extra = '\0';
    ssize_t extra_count = read(fd, &extra, 1U);
    if (extra_count < 0 && errno == EINTR) {
        do {
            extra_count = read(fd, &extra, 1U);
        } while (extra_count < 0 && errno == EINTR);
    }
    (void)close(fd);
    if (failed || extra_count != 0 || used == 0U ||
        !g_utf8_validate(buffer, (gssize)used, NULL)) return NULL;
    buffer[used] = '\0';
    g_strstrip(buffer);
    return buffer[0] ? g_strdup(buffer) : NULL;
}

static gboolean read_level(const gchar *directory, const gchar *file,
                           guint64 *level)
{
    gchar *path = g_build_filename(directory, file, NULL);
    gchar *text = path ? read_attribute(path) : NULL;
    g_free(path);
    if (!text) return FALSE;
    if (*text == '-' || *text == '+') {
        g_free(text);
        return FALSE;
    }
    errno = 0;
    gchar *end = NULL;
    guint64 parsed = g_ascii_strtoull(text, &end, 10);
    gboolean valid = errno == 0 && end != text && *end == '\0' &&
                     parsed <= MC_DISPLAY_NUMBER_LIMIT;
    g_free(text);
    if (!valid) return FALSE;
    *level = parsed;
    return TRUE;
}

static gboolean valid_device_name(const gchar *name)
{
    return name && *name && strlen(name) <= MC_DISPLAY_NAME_LIMIT &&
        g_utf8_validate(name, -1, NULL) &&
        !strchr(name, '/') && g_strcmp0(name, ".") != 0 &&
        g_strcmp0(name, "..") != 0;
}

static gboolean is_keyboard_backlight(const gchar *name)
{
    return g_str_has_suffix(name, "kbd_backlight");
}

static void add_directory_devices(const struct mc_platform_roots *roots,
                                  const gchar *relative_root,
                                  gboolean keyboard, const gchar *output_name,
                                  GVariantBuilder *status,
                                  GVariantBuilder *capabilities)
{
    gchar *root = g_build_filename(roots->sysfs_root, relative_root, NULL);
    GDir *directory = root ? g_dir_open(root, 0, NULL) : NULL;
    GVariantBuilder devices;
    g_variant_builder_init(&devices, G_VARIANT_TYPE("a(sa{sv})"));
    guint added = 0U;
    if (directory) {
        for (guint scanned = 0U; scanned < MC_DISPLAY_SCAN_LIMIT; scanned++) {
            const gchar *name = g_dir_read_name(directory);
            if (!name) break;
            if (!valid_device_name(name) ||
                is_keyboard_backlight(name) != keyboard) continue;
            gchar *device = g_build_filename(root, name, NULL);
            guint64 current = 0U, maximum = 0U;
            gboolean valid = device &&
                read_level(device, "brightness", &current) &&
                read_level(device, "max_brightness", &maximum) &&
                maximum > 0U && current <= maximum;
            if (valid && added < MC_DISPLAY_DEVICE_LIMIT) {
                GVariantBuilder properties;
                g_variant_builder_init(&properties, G_VARIANT_TYPE("a{sv}"));
                g_variant_builder_add(&properties, "{sv}", "provider",
                                      g_variant_new_string("linux-sysfs"));
                g_variant_builder_add(&properties, "{sv}", "current",
                                      g_variant_new_uint64(current));
                g_variant_builder_add(&properties, "{sv}", "maximum",
                                      g_variant_new_uint64(maximum));
                g_variant_builder_add(&properties, "{sv}", "percentage",
                    g_variant_new_double(100.0 * (gdouble)current /
                                         (gdouble)maximum));
                gchar *id = g_strdup_printf("%s:%s",
                    keyboard ? "keyboard-backlight" : "backlight", name);
                g_variant_builder_add(&devices, "(s@a{sv})", id,
                                      g_variant_builder_end(&properties));
                g_free(id);
                added++;
            }
            g_free(device);
        }
        g_dir_close(directory);
    }
    g_free(root);
    g_variant_builder_add(status, "{sv}", output_name,
                          g_variant_builder_end(&devices));
    if (added > 0U)
        g_variant_builder_add(capabilities, "s", keyboard
            ? "display.keyboard-backlight-read" : "display.backlight-read");
}

GVariant *mc_display_status(const struct mc_platform_roots *roots,
                            GVariant **capabilities)
{
    GVariantBuilder status;
    g_variant_builder_init(&status, G_VARIANT_TYPE("a{sv}"));
    GVariantBuilder capability_builder;
    g_variant_builder_init(&capability_builder, G_VARIANT_TYPE("as"));
    if (roots && roots->sysfs_root) {
        add_directory_devices(roots, "class/backlight", FALSE, "backlights",
                              &status, &capability_builder);
        add_directory_devices(roots, "class/leds", TRUE,
                              "keyboard-backlights", &status,
                              &capability_builder);
    } else {
        g_variant_builder_add(&status, "{sv}", "backlights",
            g_variant_new_array(G_VARIANT_TYPE("(sa{sv})"), NULL, 0U));
        g_variant_builder_add(&status, "{sv}", "keyboard-backlights",
            g_variant_new_array(G_VARIANT_TYPE("(sa{sv})"), NULL, 0U));
    }
    if (capabilities) {
        *capabilities = g_variant_builder_end(&capability_builder);
    } else {
        g_variant_builder_clear(&capability_builder);
    }
    return g_variant_builder_end(&status);
}
