#include "session_identity_policy.h"

#include <string.h>

static const uid_t test_uid = 1000U;

static void assert_denied(const gchar *session_id, const gchar *inherited_id,
    uid_t logind_uid, uid_t process_uid, uid_t process_euid,
    gboolean active, const gchar *type, const gchar *display)
{
    GError *error = NULL;
    g_assert_false(mc_session_identity_policy_validate(session_id,
        inherited_id, logind_uid, process_uid, process_euid, active, type,
        display, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED);
    g_clear_error(&error);
}

static void test_valid_x11_and_startx_tty(void)
{
    GError *error = NULL;
    g_assert_true(mc_session_identity_policy_validate("c1", "c1", test_uid,
        test_uid, test_uid, TRUE, "x11", ":0", &error));
    g_assert_no_error(error);
    g_assert_true(mc_session_identity_policy_validate("c1", "c1", test_uid,
        test_uid, test_uid, TRUE, "tty", ":0", &error));
    g_assert_no_error(error);
}

static void test_rejects_session_mismatch_and_inactive(void)
{
    assert_denied("c1", "c2", test_uid, test_uid, test_uid,
                  TRUE, "x11", ":0");
    assert_denied("c1", "c1", test_uid, test_uid, test_uid,
                  FALSE, "x11", ":0");
}

static void test_rejects_uid_mismatch_root_and_wayland(void)
{
    assert_denied("c1", "c1", test_uid + 1U, test_uid, test_uid,
                  TRUE, "x11", ":0");
    assert_denied("c1", "c1", test_uid, test_uid, 0U,
                  TRUE, "x11", ":0");
    assert_denied("c1", "c1", test_uid, test_uid, test_uid,
                  TRUE, "wayland", ":0");
}

static void test_rejects_missing_or_overlong_display(void)
{
    assert_denied("c1", "c1", test_uid, test_uid, test_uid,
                  TRUE, "x11", NULL);
    gchar display[514];
    memset(display, 'x', sizeof(display) - 1U);
    display[sizeof(display) - 1U] = '\0';
    assert_denied("c1", "c1", test_uid, test_uid, test_uid,
                  TRUE, "x11", display);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/session-identity-policy/valid-x11-tty",
                    test_valid_x11_and_startx_tty);
    g_test_add_func("/session-identity-policy/session-mismatch-inactive",
                    test_rejects_session_mismatch_and_inactive);
    g_test_add_func("/session-identity-policy/uid-root-wayland",
                    test_rejects_uid_mismatch_root_and_wayland);
    g_test_add_func("/session-identity-policy/display-bounds",
                    test_rejects_missing_or_overlong_display);
    return g_test_run();
}
