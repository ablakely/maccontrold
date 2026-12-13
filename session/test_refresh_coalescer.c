#include "refresh_coalescer.h"

typedef struct {
    GMainLoop *loop;
    guint callbacks;
} TestRefresh;

static void on_refresh(gpointer data)
{
    TestRefresh *test = data;
    test->callbacks++;
    g_main_loop_quit(test->loop);
}

static gboolean stop_loop(gpointer data)
{
    g_main_loop_quit(data);
    return G_SOURCE_REMOVE;
}

static void test_burst_is_coalesced(void)
{
    TestRefresh test = {g_main_loop_new(NULL, FALSE), 0};
    McSessionRefreshCoalescer *coalescer =
        mc_session_refresh_coalescer_new(NULL, 10, on_refresh, &test, NULL);
    g_assert_nonnull(coalescer);
    for (guint i = 0; i < 100U; i++)
        mc_session_refresh_coalescer_queue(coalescer);
    g_main_loop_run(test.loop);
    g_assert_cmpuint(test.callbacks, ==, 1U);
    mc_session_refresh_coalescer_free(coalescer);
    g_main_loop_unref(test.loop);
}

static void test_cancel_removes_pending_refresh(void)
{
    TestRefresh test = {g_main_loop_new(NULL, FALSE), 0};
    McSessionRefreshCoalescer *coalescer =
        mc_session_refresh_coalescer_new(NULL, 50, on_refresh, &test, NULL);
    g_assert_nonnull(coalescer);
    mc_session_refresh_coalescer_queue(coalescer);
    mc_session_refresh_coalescer_cancel(coalescer);
    GSource *source = g_timeout_source_new(10);
    g_source_set_callback(source, stop_loop, test.loop, NULL);
    g_source_attach(source, NULL);
    g_source_unref(source);
    g_main_loop_run(test.loop);
    g_assert_cmpuint(test.callbacks, ==, 0U);
    mc_session_refresh_coalescer_free(coalescer);
    g_main_loop_unref(test.loop);
}

static void test_reject_invalid_delay_or_callback(void)
{
    g_assert_null(mc_session_refresh_coalescer_new(NULL, 0, on_refresh,
                                                    NULL, NULL));
    g_assert_null(mc_session_refresh_coalescer_new(NULL, 1001, on_refresh,
                                                    NULL, NULL));
    g_assert_null(mc_session_refresh_coalescer_new(NULL, 10, NULL, NULL, NULL));
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/session-refresh/coalesce-burst", test_burst_is_coalesced);
    g_test_add_func("/session-refresh/cancel", test_cancel_removes_pending_refresh);
    g_test_add_func("/session-refresh/invalid-input", test_reject_invalid_delay_or_callback);
    return g_test_run();
}
