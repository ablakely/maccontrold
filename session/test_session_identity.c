#include "session_identity.h"

#include <string.h>

static void test_known_session_name_round_trip(void)
{
    GError *error = NULL;
    gchar *name = mc_session_bus_name("c2", &error);
    g_assert_no_error(error);
    g_assert_cmpstr(name, ==,
        "org.maccontrol.Maccontrold.Session.S_6332");
    gchar *session_id = mc_session_id_from_bus_name(name, &error);
    g_assert_no_error(error);
    g_assert_cmpstr(session_id, ==, "c2");
    g_free(session_id);
    g_free(name);
}

static void test_arbitrary_utf8_session_id_is_encoded(void)
{
    const gchar *original = "graphical.session/42";
    GError *error = NULL;
    gchar *name = mc_session_bus_name(original, &error);
    g_assert_no_error(error);
    g_assert_true(g_dbus_is_name(name));
    g_assert_null(strchr(name, '/'));
    gchar *session_id = mc_session_id_from_bus_name(name, &error);
    g_assert_no_error(error);
    g_assert_cmpstr(session_id, ==, original);
    g_free(session_id);
    g_free(name);
}

static void test_maximum_length_session_id(void)
{
    gchar session[MC_SESSION_ID_MAX_BYTES + 1U];
    memset(session, 'x', sizeof(session) - 1U);
    session[sizeof(session) - 1U] = '\0';
    GError *error = NULL;
    gchar *name = mc_session_bus_name(session, &error);
    g_assert_no_error(error);
    g_assert_cmpuint(strlen(name), <, 255U);
    gchar *decoded = mc_session_id_from_bus_name(name, &error);
    g_assert_no_error(error);
    g_assert_cmpstr(decoded, ==, session);
    g_free(decoded);
    g_free(name);
}

static void test_reject_malformed_session_ids(void)
{
    gchar overlong[MC_SESSION_ID_MAX_BYTES + 2U];
    memset(overlong, 'x', sizeof(overlong) - 1U);
    overlong[sizeof(overlong) - 1U] = '\0';
    const gchar *invalid[] = { NULL, "", "bad\nvalue", "bad\177value",
                               overlong, "bad\xffvalue" };
    for (gsize i = 0; i < G_N_ELEMENTS(invalid); i++) {
        GError *error = NULL;
        gchar *name = mc_session_bus_name(invalid[i], &error);
        g_assert_null(name);
        g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
        g_clear_error(&error);
    }
}

static void test_reject_malformed_bus_names(void)
{
    const gchar *invalid[] = {
        NULL,
        "org.maccontrol.Maccontrold.Session.S_",
        "org.maccontrol.Maccontrold.Session.S_633",
        "org.maccontrol.Maccontrold.Session.S_zz",
        "org.maccontrol.Maccontrold.Session.S_00",
        "org.maccontrol.Maccontrold.Other.S_6332",
        "org.maccontrol.Maccontrold.Session.S_6332.extra"
    };
    for (gsize i = 0; i < G_N_ELEMENTS(invalid); i++) {
        GError *error = NULL;
        gchar *session_id = mc_session_id_from_bus_name(invalid[i], &error);
        g_assert_null(session_id);
        g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
        g_clear_error(&error);
    }
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/session-identity/round-trip-known",
                    test_known_session_name_round_trip);
    g_test_add_func("/session-identity/round-trip-utf8",
                    test_arbitrary_utf8_session_id_is_encoded);
    g_test_add_func("/session-identity/maximum-length",
                    test_maximum_length_session_id);
    g_test_add_func("/session-identity/reject-session-id",
                    test_reject_malformed_session_ids);
    g_test_add_func("/session-identity/reject-bus-name",
                    test_reject_malformed_bus_names);
    return g_test_run();
}
