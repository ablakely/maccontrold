#include "query_controller.h"

typedef struct {
    GMainLoop *loop;
    McSessionQueryController *controller;
    guint starts;
    guint timeouts;
    guint64 last_generation;
    gboolean invalidate_during_first;
    gboolean complete_immediately;
} TestQuery;

static void on_start(guint64 generation, gpointer data)
{
    TestQuery *test = data;
    test->starts++;
    test->last_generation = generation;
    if (test->invalidate_during_first && test->starts == 1U)
        mc_session_query_controller_invalidate(test->controller);
    if (test->complete_immediately)
        g_assert_true(mc_session_query_controller_complete(test->controller,
                                                             generation));
    if (test->starts >= 2U || test->timeouts)
        g_main_loop_quit(test->loop);
}

static void on_timeout(guint64 generation, gpointer data)
{
    TestQuery *test = data;
    test->timeouts++;
    test->last_generation = generation;
    g_main_loop_quit(test->loop);
}

static void test_in_flight_events_schedule_one_follow_up(void)
{
    TestQuery test = {.loop = g_main_loop_new(NULL, FALSE),
                      .invalidate_during_first = TRUE,
                      .complete_immediately = TRUE};
    test.controller = mc_session_query_controller_new(NULL, 5, 50,
        on_start, on_timeout, &test, NULL);
    g_assert_nonnull(test.controller);
    mc_session_query_controller_invalidate(test.controller);
    g_main_loop_run(test.loop);
    g_assert_cmpuint(test.starts, ==, 2U);
    g_assert_cmpuint(test.timeouts, ==, 0U);
    g_assert_cmpuint(test.last_generation, ==, 2U);
    g_assert_false(mc_session_query_controller_is_in_flight(test.controller));
    mc_session_query_controller_free(test.controller);
    g_main_loop_unref(test.loop);
}

static void test_deadline_ignores_late_completion(void)
{
    TestQuery test = {.loop = g_main_loop_new(NULL, FALSE)};
    test.controller = mc_session_query_controller_new(NULL, 1, 5,
        on_start, on_timeout, &test, NULL);
    g_assert_nonnull(test.controller);
    mc_session_query_controller_invalidate(test.controller);
    g_main_loop_run(test.loop);
    g_assert_cmpuint(test.starts, ==, 1U);
    g_assert_cmpuint(test.timeouts, ==, 1U);
    g_assert_true(mc_session_query_controller_is_in_flight(test.controller));
    mc_session_query_controller_invalidate(test.controller);
    g_assert_false(mc_session_query_controller_complete(test.controller,
                                                         test.last_generation));
    g_assert_cmpuint(test.timeouts, ==, 1U);
    g_assert_false(mc_session_query_controller_is_in_flight(test.controller));
    g_main_loop_run(test.loop);
    g_assert_cmpuint(test.starts, ==, 2U);
    g_assert_cmpuint(test.timeouts, ==, 1U);
    mc_session_query_controller_free(test.controller);
    g_main_loop_unref(test.loop);
}

static void test_timeout_rejects_unbounded_configuration(void)
{
    g_assert_null(mc_session_query_controller_new(NULL, 5, 0,
        on_start, on_timeout, NULL, NULL));
    g_assert_null(mc_session_query_controller_new(NULL, 5, 2001,
        on_start, on_timeout, NULL, NULL));
    g_assert_null(mc_session_query_controller_new(NULL, 5, 10,
        NULL, on_timeout, NULL, NULL));
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/session-query/follow-up", test_in_flight_events_schedule_one_follow_up);
    g_test_add_func("/session-query/deadline", test_deadline_ignores_late_completion);
    g_test_add_func("/session-query/bounds", test_timeout_rejects_unbounded_configuration);
    return g_test_run();
}
