#include "power_profile_client.h"

#include <gio/gio.h>
#include <string.h>
#include <sys/wait.h>

#ifndef MC_MACCTL_PATH
#error "MC_MACCTL_PATH must name the build-tree macctl executable"
#endif

#define PROFILE_NAME "org.freedesktop.UPower.PowerProfiles"
#define PROFILE_PATH "/org/freedesktop/UPower/PowerProfiles"
#define PROFILE_IFACE "org.freedesktop.UPower.PowerProfiles"

typedef struct {
    GTestDBus *bus;
    GDBusConnection *client;
    GDBusConnection *provider;
    guint registration;
    guint set_calls;
    gchar *active;
    GMainLoop *provider_loop;
    GThread *provider_thread;
    const gchar *provider_name;
    const gchar *provider_path;
    const gchar *provider_interface;
    gboolean ignore_set;
    gboolean interactive_authorization_requested;
} Fixture;

static const gchar provider_xml[] =
    "<node><interface name='org.freedesktop.DBus.Properties'>"
    "<method name='GetAll'><arg type='s' direction='in'/>"
    "<arg type='a{sv}' direction='out'/></method>"
    "<method name='Get'><arg type='s' direction='in'/>"
    "<arg type='s' direction='in'/><arg type='v' direction='out'/></method>"
    "<method name='Set'><arg type='s' direction='in'/>"
    "<arg type='s' direction='in'/><arg type='v' direction='in'/></method>"
    "</interface></node>";

static GVariant *make_profiles(void)
{
    GVariantBuilder profiles;
    g_variant_builder_init(&profiles, G_VARIANT_TYPE("aa{sv}"));
    const gchar *names[] = {"power-saver", "balanced", "performance"};
    for (gsize i = 0U; i < G_N_ELEMENTS(names); i++) {
        GVariantBuilder item;
        g_variant_builder_init(&item, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&item, "{sv}", "Profile",
                              g_variant_new_string(names[i]));
        g_variant_builder_add(&item, "{sv}", "Driver",
                              g_variant_new_string("test"));
        g_variant_builder_add_value(&profiles, g_variant_builder_end(&item));
    }
    return g_variant_builder_end(&profiles);
}

static void provider_method_call(GDBusConnection *connection,
    const gchar *sender, const gchar *object_path, const gchar *interface_name,
    const gchar *method_name, GVariant *parameters,
    GDBusMethodInvocation *invocation, gpointer user_data)
{
    Fixture *fixture = user_data;
    (void)connection;
    (void)sender;
    (void)object_path;
    (void)interface_name;
    if (g_strcmp0(method_name, "GetAll") == 0) {
        const gchar *interface = NULL;
        g_variant_get(parameters, "(&s)", &interface);
        g_assert_cmpstr(interface, ==, fixture->provider_interface);
        GVariantBuilder properties;
        g_variant_builder_init(&properties, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&properties, "{sv}", "ActiveProfile",
            g_variant_new_string(fixture->active));
        g_variant_builder_add(&properties, "{sv}", "Profiles",
                              make_profiles());
        g_dbus_method_invocation_return_value(invocation,
            g_variant_new("(@a{sv})", g_variant_builder_end(&properties)));
    } else if (g_strcmp0(method_name, "Set") == 0) {
        GDBusMessage *message = g_dbus_method_invocation_get_message(
            invocation);
        fixture->interactive_authorization_requested =
            (g_dbus_message_get_flags(message) &
             G_DBUS_MESSAGE_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION) != 0;
        const gchar *interface = NULL, *property = NULL;
        GVariant *boxed = NULL;
        g_variant_get(parameters, "(&s&s@v)", &interface, &property, &boxed);
        g_assert_cmpstr(interface, ==, fixture->provider_interface);
        g_assert_cmpstr(property, ==, "ActiveProfile");
        GVariant *value = g_variant_get_variant(boxed);
        g_assert_true(g_variant_is_of_type(value, G_VARIANT_TYPE_STRING));
        if (!fixture->ignore_set) {
            g_free(fixture->active);
            fixture->active = g_variant_dup_string(value, NULL);
        }
        fixture->set_calls++;
        g_variant_unref(value);
        g_variant_unref(boxed);
        g_dbus_method_invocation_return_value(invocation,
                                               g_variant_new("()"));
    } else if (g_strcmp0(method_name, "Get") == 0) {
        const gchar *interface = NULL, *property = NULL;
        g_variant_get(parameters, "(&s&s)", &interface, &property);
        g_assert_cmpstr(interface, ==, fixture->provider_interface);
        g_assert_cmpstr(property, ==, "ActiveProfile");
        g_dbus_method_invocation_return_value(invocation,
            g_variant_new("(v)", g_variant_new_string(fixture->active)));
    } else {
        g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR,
            G_DBUS_ERROR_UNKNOWN_METHOD, "unknown test method");
    }
}

static const GDBusInterfaceVTable provider_vtable = {
    .method_call = provider_method_call
};

static gpointer run_provider(gpointer data)
{
    g_main_loop_run(data);
    return NULL;
}

static GDBusConnection *open_connection(const gchar *address, GError **error)
{
    return g_dbus_connection_new_for_address_sync(address,
        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION, NULL, NULL, error);
}

static void own_provider_name(GDBusConnection *connection, const gchar *name,
                              GError **error)
{
    GVariant *reply = g_dbus_connection_call_sync(connection,
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "RequestName",
        g_variant_new("(su)", name, 0U), G_VARIANT_TYPE("(u)"),
        G_DBUS_CALL_FLAGS_NONE, 1000, NULL, error);
    if (!reply) return;
    guint32 result = 0U;
    g_variant_get(reply, "(u)", &result);
    g_assert_cmpuint(result, ==, 1U);
    g_variant_unref(reply);
}

static void release_provider_name(GDBusConnection *connection,
                                  const gchar *name)
{
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_sync(connection,
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "ReleaseName", g_variant_new("(s)", name),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    g_assert_no_error(error);
    g_assert_nonnull(reply);
    guint32 result = 0U;
    g_variant_get(reply, "(u)", &result);
    g_assert_cmpuint(result, ==, 1U);
    g_variant_unref(reply);
}

static void register_provider(Fixture *fixture)
{
    GError *error = NULL;
    GDBusNodeInfo *node = g_dbus_node_info_new_for_xml(provider_xml, &error);
    g_assert_no_error(error);
    fixture->registration = g_dbus_connection_register_object(
        fixture->provider, fixture->provider_path, node->interfaces[0],
        &provider_vtable, fixture, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpuint(fixture->registration, >, 0U);
    g_dbus_node_info_unref(node);
    own_provider_name(fixture->provider, fixture->provider_name, &error);
    g_assert_no_error(error);
}

static void switch_to_legacy_provider(Fixture *fixture)
{
    g_dbus_connection_unregister_object(fixture->provider,
                                         fixture->registration);
    fixture->registration = 0U;
    release_provider_name(fixture->provider, fixture->provider_name);
    fixture->provider_name = "net.hadess.PowerProfiles";
    fixture->provider_path = "/net/hadess/PowerProfiles";
    fixture->provider_interface = "net.hadess.PowerProfiles";
    register_provider(fixture);
}

static void remove_provider(Fixture *fixture)
{
    if (fixture->registration) {
        g_dbus_connection_unregister_object(fixture->provider,
                                             fixture->registration);
        fixture->registration = 0U;
    }
    release_provider_name(fixture->provider, fixture->provider_name);
}

static void setup(Fixture *fixture, gconstpointer data)
{
    (void)data;
    fixture->active = g_strdup("balanced");
    fixture->bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(fixture->bus);
    GError *error = NULL;
    const gchar *address = g_test_dbus_get_bus_address(fixture->bus);
    fixture->provider = open_connection(address, &error);
    g_assert_no_error(error);
    fixture->client = open_connection(address, &error);
    g_assert_no_error(error);
    g_assert_nonnull(fixture->provider);
    g_assert_nonnull(fixture->client);
    fixture->provider_name = PROFILE_NAME;
    fixture->provider_path = PROFILE_PATH;
    fixture->provider_interface = PROFILE_IFACE;
    register_provider(fixture);
    fixture->provider_loop = g_main_loop_new(NULL, FALSE);
    fixture->provider_thread = g_thread_new("profile-test-provider",
        run_provider, fixture->provider_loop);
}

static void teardown(Fixture *fixture, gconstpointer data)
{
    (void)data;
    if (fixture->registration)
        g_dbus_connection_unregister_object(fixture->provider,
                                             fixture->registration);
    g_main_loop_quit(fixture->provider_loop);
    g_thread_join(fixture->provider_thread);
    g_main_loop_unref(fixture->provider_loop);
    g_dbus_connection_close_sync(fixture->client, NULL, NULL);
    g_dbus_connection_close_sync(fixture->provider, NULL, NULL);
    g_clear_object(&fixture->client);
    g_clear_object(&fixture->provider);
    g_test_dbus_down(fixture->bus);
    g_clear_object(&fixture->bus);
    g_free(fixture->active);
}

static void test_supported_profile_sets_and_reads_back(Fixture *fixture,
                                                        gconstpointer data)
{
    (void)data;
    GError *error = NULL;
    GVariant *observed = mc_power_profile_set(fixture->client, "balanced",
                                               &error);
    g_assert_no_error(error);
    g_assert_nonnull(observed);
    g_assert_cmpstr(g_variant_get_string(observed, NULL), ==, "balanced");
    g_assert_cmpuint(fixture->set_calls, ==, 0U);
    g_variant_unref(observed);
    observed = mc_power_profile_set(fixture->client, "performance", &error);
    g_assert_no_error(error);
    g_assert_nonnull(observed);
    g_assert_cmpstr(g_variant_get_string(observed, NULL), ==, "performance");
    g_assert_cmpstr(fixture->active, ==, "performance");
    g_assert_cmpuint(fixture->set_calls, ==, 1U);
    g_assert_true(fixture->interactive_authorization_requested);
    g_variant_unref(observed);
}

static void test_unsupported_profile_is_rejected(Fixture *fixture,
                                                  gconstpointer data)
{
    (void)data;
    GError *error = NULL;
    GVariant *observed = mc_power_profile_set(fixture->client, "quiet",
                                               &error);
    g_assert_null(observed);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED);
    g_clear_error(&error);
    g_assert_cmpstr(fixture->active, ==, "balanced");
}

static void test_readback_mismatch_is_failure(Fixture *fixture,
                                               gconstpointer data)
{
    (void)data;
    fixture->ignore_set = TRUE;
    GError *error = NULL;
    GVariant *observed = mc_power_profile_set(fixture->client, "performance",
                                               &error);
    g_assert_null(observed);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_FAILED);
    g_clear_error(&error);
}

static void test_invalid_name_rejected_before_bus(Fixture *fixture,
                                                   gconstpointer data)
{
    (void)fixture;
    (void)data;
    GError *error = NULL;
    GVariant *observed = mc_power_profile_set(NULL, "../balanced", &error);
    g_assert_null(observed);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
    g_clear_error(&error);
}

static void test_macctl_json_command(Fixture *fixture)
{
    gchar **environment = g_new0(gchar *, 2U);
    environment[0] = g_strdup_printf("DBUS_SYSTEM_BUS_ADDRESS=%s",
        g_test_dbus_get_bus_address(fixture->bus));
    gchar *argv[] = {MC_MACCTL_PATH, "--json", "power", "profile",
                     "balanced", NULL};
    gchar *stdout_text = NULL;
    gchar *stderr_text = NULL;
    gint wait_status = 0;
    GError *error = NULL;
    gboolean spawned = g_spawn_sync(NULL, argv, environment,
        G_SPAWN_DEFAULT, NULL, NULL, &stdout_text, &stderr_text,
        &wait_status, &error);
    g_assert_no_error(error);
    g_assert_true(spawned);
    g_assert_true(g_spawn_check_wait_status(wait_status, &error));
    g_assert_no_error(error);
    g_assert_nonnull(strstr(stdout_text,
        "\"schema-version\":1,\"operation\":\"power.profile\",\"success\":true"));
    g_assert_nonnull(strstr(stdout_text, "\"observed-profile\":\"balanced\""));
    g_assert_cmpstr(fixture->active, ==, "balanced");
    g_clear_pointer(&stdout_text, g_free);
    g_clear_pointer(&stderr_text, g_free);

    gchar *human_argv[] = {MC_MACCTL_PATH, "power", "profile", "balanced", NULL};
    g_assert_true(g_spawn_sync(NULL, human_argv, environment,
        G_SPAWN_DEFAULT, NULL, NULL, &stdout_text, &stderr_text,
        &wait_status, &error));
    g_assert_no_error(error);
    g_assert_true(g_spawn_check_wait_status(wait_status, &error));
    g_assert_no_error(error);
    g_assert_cmpstr(stdout_text, ==, "Active power profile: balanced\n");
    g_strfreev(environment);
    g_free(stdout_text);
    g_free(stderr_text);
}

static void test_macctl_rejects_unsupported_and_incomplete_requests(
    Fixture *fixture)
{
    gchar **environment = g_new0(gchar *, 2U);
    environment[0] = g_strdup_printf("DBUS_SYSTEM_BUS_ADDRESS=%s",
        g_test_dbus_get_bus_address(fixture->bus));
    gchar *stdout_text = NULL;
    gchar *stderr_text = NULL;
    gint wait_status = 0;
    GError *error = NULL;
    gchar *unsupported_argv[] = {MC_MACCTL_PATH, "power", "profile",
                                 "quiet", NULL};
    g_assert_true(g_spawn_sync(NULL, unsupported_argv, environment,
        G_SPAWN_DEFAULT, NULL, NULL, &stdout_text, &stderr_text,
        &wait_status, &error));
    g_assert_no_error(error);
    g_assert_true(WIFEXITED(wait_status));
    g_assert_cmpint(WEXITSTATUS(wait_status), ==, 1);
    g_assert_nonnull(strstr(stderr_text, "not advertised"));
    g_assert_cmpstr(fixture->active, ==, "balanced");
    g_clear_pointer(&stdout_text, g_free);
    g_clear_pointer(&stderr_text, g_free);

    gchar *incomplete_argv[] = {MC_MACCTL_PATH, "power", "profile", NULL};
    g_assert_true(g_spawn_sync(NULL, incomplete_argv, environment,
        G_SPAWN_DEFAULT, NULL, NULL, &stdout_text, &stderr_text,
        &wait_status, &error));
    g_assert_no_error(error);
    g_assert_true(WIFEXITED(wait_status));
    g_assert_cmpint(WEXITSTATUS(wait_status), ==, 2);
    g_clear_pointer(&stdout_text, g_free);
    g_clear_pointer(&stderr_text, g_free);
    g_strfreev(environment);
}

static void test_client_validation_and_readback(Fixture *fixture,
                                                gconstpointer data)
{
    test_supported_profile_sets_and_reads_back(fixture, data);
    g_free(fixture->active);
    fixture->active = g_strdup("balanced");
    test_unsupported_profile_is_rejected(fixture, data);
    test_readback_mismatch_is_failure(fixture, data);
    test_invalid_name_rejected_before_bus(fixture, data);
    test_macctl_json_command(fixture);
    test_macctl_rejects_unsupported_and_incomplete_requests(fixture);
    fixture->ignore_set = FALSE;
    g_free(fixture->active);
    fixture->active = g_strdup("balanced");
    switch_to_legacy_provider(fixture);
    GError *error = NULL;
    GVariant *observed = mc_power_profile_set(fixture->client,
                                               "power-saver", &error);
    g_assert_no_error(error);
    g_assert_nonnull(observed);
    g_assert_cmpstr(g_variant_get_string(observed, NULL), ==, "power-saver");
    g_variant_unref(observed);
    remove_provider(fixture);
    observed = mc_power_profile_set(fixture->client, "balanced", &error);
    g_assert_null(observed);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND);
    g_clear_error(&error);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add("/power-profile/client-validation-and-readback", Fixture,
        NULL, setup, test_client_validation_and_readback, teardown);
    return g_test_run();
}
