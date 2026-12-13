#define _GNU_SOURCE
#include <systemd/sd-login.h>

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int sd_pid_get_session(pid_t pid, char **ret_session)
{
    (void)pid;
    *ret_session = strdup(getenv("MC_SESSION_TEST_MISMATCH")
        ? "wrong-fixture-session" : "fixture-session");
    return *ret_session ? 0 : -ENOMEM;
}

int sd_session_get_uid(const char *session, uid_t *ret_uid)
{
    (void)session;
    *ret_uid = getuid();
    return 0;
}

int sd_session_get_type(const char *session, char **ret_type)
{
    (void)session;
    *ret_type = strdup("x11");
    return *ret_type ? 0 : -ENOMEM;
}

int sd_session_is_active(const char *session)
{
    (void)session;
    return 1;
}
