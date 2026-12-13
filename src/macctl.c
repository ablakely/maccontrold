#include "maccontrold.h"
#include "power_profile_client.h"

#include <math.h>
#include <string.h>

struct result {
    const gchar *name;
    GVariant *value;
};

static const gchar *const all_methods[] = {
    "GetVersion",
    "GetCapabilities",
    "GetPlatform",
    "GetGraphicsDevices",
    "GetPowerStatus",
    "GetDisplayStatus",
    "GetPowerProfileStatus",
    "GetCpuPowerStatus",
    "GetPolicyOwnershipStatus"
};

static const gchar *const status_methods[] = {
    "GetVersion", "GetCapabilities", "GetPlatform", "GetGraphicsDevices",
    "GetPowerStatus", "GetDisplayStatus", "GetPowerProfileStatus",
    "GetCpuPowerStatus", "GetPolicyOwnershipStatus"
};

static const gchar *const cpu_methods[] = {
    "GetCpuPowerStatus", "GetPolicyOwnershipStatus"
};

static const gchar *const power_methods[] = {
    "GetPowerStatus", "GetPowerProfileStatus"
};

static void append_json_string(GString *output, const gchar *text)
{
    g_string_append_c(output, '"');
    for (const guchar *p = (const guchar *)text; *p; p++) {
        switch (*p) {
        case '"': g_string_append(output, "\\\""); break;
        case '\\': g_string_append(output, "\\\\"); break;
        case '\b': g_string_append(output, "\\b"); break;
        case '\f': g_string_append(output, "\\f"); break;
        case '\n': g_string_append(output, "\\n"); break;
        case '\r': g_string_append(output, "\\r"); break;
        case '\t': g_string_append(output, "\\t"); break;
        default:
            if (*p < 0x20U)
                g_string_append_printf(output, "\\u%04x", (guint)*p);
            else
                g_string_append_c(output, (gchar)*p);
        }
    }
    g_string_append_c(output, '"');
}

static void append_json(GString *output, GVariant *value)
{
    if (g_variant_is_of_type(value, G_VARIANT_TYPE_VARIANT)) {
        GVariant *inner = g_variant_get_variant(value);
        append_json(output, inner);
        g_variant_unref(inner);
    } else if (g_variant_is_of_type(value, G_VARIANT_TYPE_BOOLEAN)) {
        g_string_append(output, g_variant_get_boolean(value) ? "true" : "false");
    } else if (g_variant_is_of_type(value, G_VARIANT_TYPE_STRING) ||
               g_variant_is_of_type(value, G_VARIANT_TYPE_OBJECT_PATH) ||
               g_variant_is_of_type(value, G_VARIANT_TYPE_SIGNATURE)) {
        append_json_string(output, g_variant_get_string(value, NULL));
    } else if (g_variant_is_of_type(value, G_VARIANT_TYPE_BYTE) ||
               g_variant_is_of_type(value, G_VARIANT_TYPE_INT16) ||
               g_variant_is_of_type(value, G_VARIANT_TYPE_UINT16) ||
               g_variant_is_of_type(value, G_VARIANT_TYPE_INT32) ||
               g_variant_is_of_type(value, G_VARIANT_TYPE_UINT32) ||
               g_variant_is_of_type(value, G_VARIANT_TYPE_INT64) ||
               g_variant_is_of_type(value, G_VARIANT_TYPE_UINT64) ||
               g_variant_is_of_type(value, G_VARIANT_TYPE_HANDLE)) {
        gchar *printed = g_variant_print(value, FALSE);
        g_string_append(output, printed);
        g_free(printed);
    } else if (g_variant_is_of_type(value, G_VARIANT_TYPE_DOUBLE)) {
        gdouble number = g_variant_get_double(value);
        if (isfinite(number))
            g_string_append_printf(output, "%.17g", number);
        else
            g_string_append(output, "null");
    } else if (g_variant_is_of_type(value, G_VARIANT_TYPE("a{sv}"))) {
        GVariantIter iter;
        const gchar *key = NULL;
        GVariant *child = NULL;
        gboolean first = TRUE;
        g_string_append_c(output, '{');
        g_variant_iter_init(&iter, value);
        while (g_variant_iter_next(&iter, "{&sv}", &key, &child)) {
            if (!first) g_string_append_c(output, ',');
            first = FALSE;
            append_json_string(output, key);
            g_string_append_c(output, ':');
            append_json(output, child);
            g_variant_unref(child);
        }
        g_string_append_c(output, '}');
    } else if (g_variant_is_container(value)) {
        GVariantClass klass = g_variant_classify(value);
        gboolean object_array = klass == G_VARIANT_CLASS_ARRAY &&
            g_variant_type_is_dict_entry(g_variant_type_element(
                g_variant_get_type(value)));
        if (object_array) {
            g_string_append_c(output, '{');
            GVariantIter iter;
            GVariant *entry = NULL;
            gboolean first = TRUE;
            g_variant_iter_init(&iter, value);
            while ((entry = g_variant_iter_next_value(&iter)) != NULL) {
                GVariant *key = g_variant_get_child_value(entry, 0U);
                GVariant *child = g_variant_get_child_value(entry, 1U);
                if (!first) g_string_append_c(output, ',');
                first = FALSE;
                append_json_string(output, g_variant_get_string(key, NULL));
                g_string_append_c(output, ':');
                append_json(output, child);
                g_variant_unref(key);
                g_variant_unref(child);
                g_variant_unref(entry);
            }
            g_string_append_c(output, '}');
        } else {
            g_string_append_c(output, '[');
            for (gsize i = 0; i < g_variant_n_children(value); i++) {
                if (i) g_string_append_c(output, ',');
                GVariant *child = g_variant_get_child_value(value, i);
                append_json(output, child);
                g_variant_unref(child);
            }
            g_string_append_c(output, ']');
        }
    } else {
        g_string_append(output, "null");
    }
}

static gboolean fetch_methods(GDBusConnection *connection,
                              const gchar *const *methods, gsize count,
                              struct result *results, GError **error)
{
    for (gsize i = 0; i < count; i++) {
        GVariant *reply = g_dbus_connection_call_sync(connection,
            MACCONTROLD_BUS_NAME, MACCONTROLD_OBJECT_PATH,
            MACCONTROLD_INTERFACE, methods[i], g_variant_new("()"), NULL,
            G_DBUS_CALL_FLAGS_NONE, 2500, NULL, error);
        if (!reply) {
            for (gsize j = 0; j < i; j++)
                g_clear_pointer(&results[j].value, g_variant_unref);
            return FALSE;
        }
        results[i].name = methods[i];
        results[i].value = g_strcmp0(methods[i], "GetVersion") == 0
            ? g_variant_ref(reply) : g_variant_get_child_value(reply, 0U);
        g_variant_unref(reply);
    }
    return TRUE;
}

static const gchar *const *select_methods(const gchar *command, gsize *count)
{
    if (g_strcmp0(command, "status") == 0 ||
        g_strcmp0(command, "diagnostics") == 0) {
        *count = G_N_ELEMENTS(status_methods);
        return status_methods;
    }
    if (g_strcmp0(command, "info") == 0) {
        *count = 1U;
        return &all_methods[2];
    }
    if (g_strcmp0(command, "gpu") == 0) {
        *count = 1U;
        return &all_methods[3];
    }
    if (g_strcmp0(command, "power") == 0) {
        *count = G_N_ELEMENTS(power_methods);
        return power_methods;
    }
    if (g_strcmp0(command, "battery") == 0) {
        *count = 1U;
        return &all_methods[4];
    }
    if (g_strcmp0(command, "display") == 0) {
        *count = 1U;
        return &all_methods[5];
    }
    if (g_strcmp0(command, "cpu") == 0) {
        *count = G_N_ELEMENTS(cpu_methods);
        return cpu_methods;
    }
    return NULL;
}

static void usage(const gchar *program)
{
    g_printerr("Usage: %s [--json] status|info|gpu|power|battery|display|cpu|diagnostics\n"
               "       %s [--json] power profile <provider-profile>\n",
               program, program);
}

int main(int argc, char **argv)
{
    gboolean json = FALSE;
    const gchar *command = NULL;
    const gchar *arguments[2] = {NULL, NULL};
    gsize argument_count = 0U;
    for (int i = 1; i < argc; i++) {
        if (g_strcmp0(argv[i], "--json") == 0) json = TRUE;
        else if (!command) command = argv[i];
        else if (argument_count < G_N_ELEMENTS(arguments))
            arguments[argument_count++] = argv[i];
        else {
            usage(argv[0]);
            return 2;
        }
    }
    if (!command) {
        usage(argv[0]);
        return 2;
    }
    gboolean set_profile = g_strcmp0(command, "power") == 0 &&
        argument_count == 2U && g_strcmp0(arguments[0], "profile") == 0;
    if (argument_count > 0U && !set_profile) {
        usage(argv[0]);
        g_printerr("Unexpected argument for read-only command\n");
        return 2;
    }
    if (g_strcmp0(command, "power") == 0 && argument_count == 1U) {
        usage(argv[0]);
        return 2;
    }
    gsize method_count = 0U;
    const gchar *const *methods = set_profile ? NULL :
        select_methods(command, &method_count);
    if (!set_profile && !methods) {
        usage(argv[0]);
        g_printerr("Unsupported read-only command: %s\n", command);
        return 2;
    }

    GError *error = NULL;
    GDBusConnection *connection = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL,
                                                  &error);
    if (!connection) {
        g_printerr("Cannot connect to the system bus: %s\n",
                   error->message);
        g_clear_error(&error);
        return 1;
    }
    if (set_profile) {
        GVariant *observed = mc_power_profile_set(connection, arguments[1],
                                                   &error);
        if (!observed) {
            g_printerr("Power profile request failed: %s\n",
                       error ? error->message : "provider returned no result");
            g_clear_error(&error);
            g_object_unref(connection);
            return 1;
        }
        const gchar *profile = g_variant_get_string(observed, NULL);
        if (json) {
            GString *output = g_string_new(
                "{\"schema-version\":1,\"operation\":\"power.profile\",\"success\":true,\"observed-profile\":");
            append_json_string(output, profile);
            g_string_append(output, "}\n");
            g_print("%s", output->str);
            g_string_free(output, TRUE);
        } else {
            g_print("Active power profile: %s\n", profile);
        }
        g_variant_unref(observed);
        g_object_unref(connection);
        return 0;
    }
    struct result *results = g_try_new0(struct result, method_count);
    if (!results) {
        g_printerr("Unable to allocate command result buffer\n");
        g_object_unref(connection);
        return 1;
    }
    if (!fetch_methods(connection, methods, method_count, results, &error)) {
        g_printerr("maccontrold call failed: %s\n", error->message);
        g_clear_error(&error);
        g_free(results);
        g_object_unref(connection);
        return 1;
    }

    if (json) {
        GString *output = g_string_new("{\"schema-version\":1,\"results\":{");
        for (gsize i = 0; i < method_count; i++) {
            if (i) g_string_append_c(output, ',');
            append_json_string(output, results[i].name);
            g_string_append_c(output, ':');
            append_json(output, results[i].value);
        }
        g_string_append(output, "}}\n");
        g_print("%s", output->str);
        g_string_free(output, TRUE);
    } else {
        for (gsize i = 0; i < method_count; i++) {
            g_print("%s\n", results[i].name);
            gchar *printed = g_variant_print(results[i].value, TRUE);
            g_print("%s\n", printed);
            g_free(printed);
        }
    }
    for (gsize i = 0; i < method_count; i++)
        g_variant_unref(results[i].value);
    g_free(results);
    g_object_unref(connection);
    return 0;
}
