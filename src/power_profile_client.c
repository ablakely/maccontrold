#include "power_profile_client.h"

#include <string.h>

struct provider {
    const gchar *name;
    const gchar *path;
    const gchar *interface;
};

static const struct provider providers[] = {
    { "org.freedesktop.UPower.PowerProfiles",
      "/org/freedesktop/UPower/PowerProfiles",
      "org.freedesktop.UPower.PowerProfiles" },
    { "net.hadess.PowerProfiles", "/net/hadess/PowerProfiles",
      "net.hadess.PowerProfiles" }
};

static gboolean valid_profile_name(const gchar *name)
{
    if (!name || !*name || strlen(name) > 64U) return FALSE;
    for (const guchar *p = (const guchar *)name; *p; p++)
        if (!(g_ascii_isalnum(*p) || *p == '-' || *p == '_')) return FALSE;
    return TRUE;
}

static gboolean provider_has_owner(GDBusConnection *connection,
                                   const gchar *name, GError **error)
{
    GVariant *reply = g_dbus_connection_call_sync(connection,
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "NameHasOwner", g_variant_new("(s)", name),
        G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, 300, NULL, error);
    if (!reply) return FALSE;
    gboolean has_owner = FALSE;
    g_variant_get(reply, "(b)", &has_owner);
    g_variant_unref(reply);
    return has_owner;
}

static GVariant *get_all(GDBusConnection *connection,
                         const struct provider *provider, GError **error)
{
    GVariant *reply = g_dbus_connection_call_sync(connection, provider->name,
        provider->path, "org.freedesktop.DBus.Properties", "GetAll",
        g_variant_new("(s)", provider->interface), G_VARIANT_TYPE("(a{sv})"),
        G_DBUS_CALL_FLAGS_NO_AUTO_START, 1000, NULL, error);
    if (!reply) return NULL;
    GVariant *properties = g_variant_get_child_value(reply, 0U);
    g_variant_unref(reply);
    if (g_variant_get_size(properties) > 256U * 1024U) {
        g_variant_unref(properties);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Power profile provider response exceeds bounds");
        return NULL;
    }
    return properties;
}

static gboolean profile_is_advertised(GVariant *properties,
                                      const gchar *requested,
                                      GError **error)
{
    GVariant *profiles = g_variant_lookup_value(properties, "Profiles",
                                                 G_VARIANT_TYPE("aa{sv}"));
    if (!profiles || g_variant_n_children(profiles) > 16U) {
        g_clear_pointer(&profiles, g_variant_unref);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Power profile provider returned an invalid profile list");
        return FALSE;
    }
    gboolean found = FALSE;
    for (gsize i = 0U; i < g_variant_n_children(profiles); i++) {
        GVariant *entry = g_variant_get_child_value(profiles, i);
        const gchar *name = NULL;
        gboolean valid = g_variant_lookup(entry, "Profile", "&s", &name) &&
                         valid_profile_name(name);
        if (!valid) {
            g_variant_unref(entry);
            g_variant_unref(profiles);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Power profile provider returned a malformed profile");
            return FALSE;
        }
        if (g_strcmp0(name, requested) == 0) found = TRUE;
        g_variant_unref(entry);
    }
    g_variant_unref(profiles);
    return found;
}

GVariant *mc_power_profile_set(GDBusConnection *connection,
                               const gchar *requested_profile,
                               GError **error)
{
    if (!G_IS_DBUS_CONNECTION(connection) ||
        !valid_profile_name(requested_profile)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Power profile name is invalid or out of bounds");
        return NULL;
    }
    const struct provider *provider = NULL;
    for (gsize i = 0U; i < G_N_ELEMENTS(providers); i++) {
        GError *owner_error = NULL;
        gboolean owned = provider_has_owner(connection, providers[i].name,
                                             &owner_error);
        if (owner_error) {
            g_propagate_error(error, owner_error);
            return NULL;
        }
        if (owned) {
            provider = &providers[i];
            break;
        }
    }
    if (!provider) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                            "No power profile provider is available");
        return NULL;
    }
    GVariant *properties = get_all(connection, provider, error);
    if (!properties) return NULL;
    const gchar *active = NULL;
    if (!g_variant_lookup(properties, "ActiveProfile", "&s", &active) ||
        !valid_profile_name(active)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Power profile provider returned an invalid active profile");
        g_variant_unref(properties);
        return NULL;
    }
    if (!profile_is_advertised(properties, active, error)) {
        if (!error || !*error)
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Active power profile is absent from the advertised list");
        g_variant_unref(properties);
        return NULL;
    }
    if (!profile_is_advertised(properties, requested_profile, error)) {
        if (!error || !*error)
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                                "Requested power profile is not advertised");
        g_variant_unref(properties);
        return NULL;
    }
    if (g_strcmp0(active, requested_profile) == 0) {
        g_variant_unref(properties);
        return g_variant_ref_sink(g_variant_new_string(requested_profile));
    }
    g_variant_unref(properties);

    GVariant *reply = g_dbus_connection_call_sync(connection, provider->name,
        provider->path, "org.freedesktop.DBus.Properties", "Set",
        g_variant_new("(ssv)", provider->interface, "ActiveProfile",
                      g_variant_new_string(requested_profile)),
        G_VARIANT_TYPE("()"),
        G_DBUS_CALL_FLAGS_NO_AUTO_START |
            G_DBUS_CALL_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION,
        2000, NULL, error);
    if (!reply) return NULL;
    g_variant_unref(reply);

    reply = g_dbus_connection_call_sync(connection, provider->name,
        provider->path, "org.freedesktop.DBus.Properties", "Get",
        g_variant_new("(ss)", provider->interface, "ActiveProfile"),
        G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NO_AUTO_START, 1500, NULL,
        error);
    if (!reply) return NULL;
    GVariant *boxed = g_variant_get_child_value(reply, 0U);
    GVariant *observed = g_variant_get_variant(boxed);
    g_variant_unref(boxed);
    g_variant_unref(reply);
    if (!g_variant_is_of_type(observed, G_VARIANT_TYPE_STRING) ||
        g_strcmp0(g_variant_get_string(observed, NULL),
                  requested_profile) != 0) {
        g_variant_unref(observed);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "Power profile provider did not confirm the requested profile");
        return NULL;
    }
    return observed;
}
