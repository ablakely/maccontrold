#include "maccontrold.h"

#define MC_SWITCHEROO_GPU_LIMIT 64U
#define MC_SWITCHEROO_REPLY_LIMIT (2U * 1024U * 1024U)
#define MC_SWITCHEROO_ENV_LIMIT 32U
#define MC_SWITCHEROO_NAME_LIMIT 128U
#define MC_SWITCHEROO_VARIABLE_LIMIT 128U
#define MC_SWITCHEROO_VALUE_LIMIT 1024U

static gboolean valid_text(const gchar *text, gsize limit)
{
    return text && *text && strlen(text) <= limit &&
        g_utf8_validate(text, -1, NULL);
}

static gboolean parse_gpu(GVariant *gpu, guint index,
                          GVariantBuilder *devices, GError **error)
{
    const gchar *name = NULL;
    gboolean is_default = FALSE;
    GVariant *name_value = g_variant_lookup_value(gpu, "Name",
                                                   G_VARIANT_TYPE_STRING);
    GVariant *default_value = g_variant_lookup_value(gpu, "Default",
                                                      G_VARIANT_TYPE_BOOLEAN);
    GVariant *environment = g_variant_lookup_value(gpu, "Environment", NULL);
    if (!name_value || !default_value ||
        !g_variant_lookup(gpu, "Name", "&s", &name) ||
        !valid_text(name, MC_SWITCHEROO_NAME_LIMIT)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
            "switcheroo-control GPU is missing a valid Name or Default");
        g_clear_pointer(&name_value, g_variant_unref);
        g_clear_pointer(&default_value, g_variant_unref);
        g_clear_pointer(&environment, g_variant_unref);
        return FALSE;
    }
    g_variant_get(default_value, "b", &is_default);
    if (environment && !g_variant_is_of_type(environment,
                                              G_VARIANT_TYPE_STRING_ARRAY)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
            "switcheroo-control Environment has an invalid type");
        g_variant_unref(environment);
        g_variant_unref(name_value);
        g_variant_unref(default_value);
        return FALSE;
    }

    GVariantBuilder pairs;
    g_variant_builder_init(&pairs, G_VARIANT_TYPE("a(ss)"));
    if (environment) {
        gsize count = g_variant_n_children(environment);
        if ((count % 2U) != 0U || count > 2U * MC_SWITCHEROO_ENV_LIMIT) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                "switcheroo-control Environment must contain bounded name/value pairs");
            g_variant_unref(environment);
            g_variant_unref(name_value);
            g_variant_unref(default_value);
            g_variant_builder_clear(&pairs);
            return FALSE;
        }
        for (gsize i = 0; i < count; i += 2U) {
            GVariant *key_value = g_variant_get_child_value(environment, i);
            GVariant *value_value = g_variant_get_child_value(environment, i + 1U);
            const gchar *key = g_variant_get_string(key_value, NULL);
            const gchar *value = g_variant_get_string(value_value, NULL);
            gboolean key_valid = valid_text(key, MC_SWITCHEROO_VARIABLE_LIMIT);
            if (key_valid && !g_ascii_isalpha(key[0]) && key[0] != '_')
                key_valid = FALSE;
            for (const gchar *p = key; key_valid && *p; p++)
                key_valid = g_ascii_isalnum(*p) || *p == '_';
            gboolean value_valid = strlen(value) <= MC_SWITCHEROO_VALUE_LIMIT &&
                g_utf8_validate(value, -1, NULL);
            if (!key_valid || !value_valid) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                    "switcheroo-control Environment contains an invalid or oversized pair");
                g_variant_unref(key_value);
                g_variant_unref(value_value);
                g_variant_unref(environment);
                g_variant_unref(name_value);
                g_variant_unref(default_value);
                g_variant_builder_clear(&pairs);
                return FALSE;
            }
            g_variant_builder_add(&pairs, "(ss)", key, value);
            g_variant_unref(key_value);
            g_variant_unref(value_value);
        }
        g_variant_unref(environment);
    }

    GVariantBuilder properties;
    g_variant_builder_init(&properties, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&properties, "{sv}", "provider",
                          g_variant_new_string("switcheroo-control"));
    g_variant_builder_add(&properties, "{sv}", "gpu-name",
                          g_variant_new_string(name));
    g_variant_builder_add(&properties, "{sv}", "is-default",
                          g_variant_new_boolean(is_default));
    g_variant_builder_add(&properties, "{sv}", "launch-environment",
                          g_variant_builder_end(&pairs));
    gchar *id = g_strdup_printf("switcheroo:%u", index);
    g_variant_builder_add(devices, "(s@a{sv})", id,
                          g_variant_builder_end(&properties));
    g_free(id);
    g_variant_unref(name_value);
    g_variant_unref(default_value);
    return TRUE;
}

GVariant *mc_switcheroo_devices(GVariant *properties, GError **error)
{
    GVariantBuilder devices;
    g_variant_builder_init(&devices, G_VARIANT_TYPE("a(sa{sv})"));
    if (!properties || !g_variant_is_of_type(properties,
                                              G_VARIANT_TYPE("a{sv}"))) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "switcheroo-control properties have an invalid type");
        g_variant_builder_clear(&devices);
        return NULL;
    }
    if (g_variant_get_size(properties) > MC_SWITCHEROO_REPLY_LIMIT) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "switcheroo-control properties exceed the size limit");
        g_variant_builder_clear(&devices);
        return NULL;
    }

    GVariant *gpus = g_variant_lookup_value(properties, "GPUs",
                                             G_VARIANT_TYPE("a(a{sv})"));
    GVariant *number = g_variant_lookup_value(properties, "NumGPUs",
                                               G_VARIANT_TYPE_UINT32);
    if (!gpus || !number || g_variant_n_children(gpus) > MC_SWITCHEROO_GPU_LIMIT) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
            "switcheroo-control GPU list or count is missing or out of bounds");
        g_clear_pointer(&gpus, g_variant_unref);
        g_clear_pointer(&number, g_variant_unref);
        g_variant_builder_clear(&devices);
        return NULL;
    }
    guint32 expected = 0U;
    g_variant_get(number, "u", &expected);
    g_variant_unref(number);
    gsize count = g_variant_n_children(gpus);
    if (expected != count) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
            "switcheroo-control NumGPUs does not match the GPU list");
        g_variant_unref(gpus);
        g_variant_builder_clear(&devices);
        return NULL;
    }

    for (gsize i = 0; i < count; i++) {
        GVariant *tuple = g_variant_get_child_value(gpus, i);
        GVariant *gpu = g_variant_get_child_value(tuple, 0U);
        g_variant_unref(tuple);
        gboolean valid = parse_gpu(gpu, (guint)i, &devices, error);
        g_variant_unref(gpu);
        if (!valid) {
            g_variant_unref(gpus);
            g_variant_builder_clear(&devices);
            return NULL;
        }
    }
    g_variant_unref(gpus);
    return g_variant_builder_end(&devices);
}
