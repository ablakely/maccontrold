#include "randr_events.h"

#include <glib.h>

static void test_event_types(void)
{
    guint8 first_event = 90U;
    g_assert_true(mc_session_randr_event_is_change(first_event, first_event));
    g_assert_true(mc_session_randr_event_is_change(first_event + 1U,
                                                   first_event));
    g_assert_true(mc_session_randr_event_is_change((first_event + 1U) | 0x80U,
                                                   first_event));
    g_assert_false(mc_session_randr_event_is_change(first_event + 2U,
                                                    first_event));
    g_assert_false(mc_session_randr_event_is_change(1U, first_event));
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/randr-events/event-types", test_event_types);
    return g_test_run();
}
