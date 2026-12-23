// Unit tests for HoldToClose (src/input/HoldToClose.h), which decides what the
// CardputerZero's Esc key means.
//
// A short press of Esc cancels, and on a page with nothing to cancel it turns
// the screen off. Holding Esc for three seconds closes the app, which the
// launcher does by itself at that moment. The short press therefore has to wait
// for the release: acting on the press turned the screen off at the start of
// every hold, so nothing could tell the user what holding does.
//
// Regressions guarded: a tap acting on press or going missing, a hold also
// acting as a tap when it is let go, the hint appearing for an ordinary tap or
// staying up after release, a countdown redrawn on every poll or showing the
// wrong number, closing early or more than once, and any of these going wrong
// when the millisecond clock wraps.
#include "TestUtil.h"
#include <unity.h>

#include "input/HoldToClose.h"

using Action = HoldToClose::Action;

static void assertAction(Action expected, Action actual, int line)
{
    UNITY_TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(actual), line, "wrong action");
}
#define ASSERT_ACTION(expected, actual) assertAction(expected, actual, __LINE__)

void setUp(void) {}
void tearDown(void) {}

void test_tap_acts_on_release_only()
{
    HoldToClose key;
    key.press(1000);
    ASSERT_ACTION(Action::None, key.poll(1000));
    ASSERT_ACTION(Action::None, key.poll(1499));
    ASSERT_ACTION(Action::Tap, key.release());
    ASSERT_ACTION(Action::None, key.poll(9000));
}

void test_release_without_a_press_does_nothing()
{
    HoldToClose key;
    ASSERT_ACTION(Action::None, key.poll(9000));
    ASSERT_ACTION(Action::None, key.release());
}

void test_hold_counts_down_once_per_second()
{
    HoldToClose key;
    key.press(1000);
    ASSERT_ACTION(Action::ShowHint, key.poll(1500));
    TEST_ASSERT_EQUAL(3, key.secondsLeft());
    ASSERT_ACTION(Action::None, key.poll(1999));
    ASSERT_ACTION(Action::ShowHint, key.poll(2000));
    TEST_ASSERT_EQUAL(2, key.secondsLeft());
    ASSERT_ACTION(Action::None, key.poll(2500));
    ASSERT_ACTION(Action::ShowHint, key.poll(3000));
    TEST_ASSERT_EQUAL(1, key.secondsLeft());
    ASSERT_ACTION(Action::None, key.poll(3999));
}

void test_release_during_the_hint_hides_it_and_is_not_a_tap()
{
    HoldToClose key;
    key.press(0);
    key.poll(700);
    ASSERT_ACTION(Action::HideHint, key.release());
    ASSERT_ACTION(Action::None, key.poll(4000));
    key.press(5000);
    ASSERT_ACTION(Action::Tap, key.release());
}

void test_close_comes_once_at_three_seconds()
{
    HoldToClose key;
    key.press(0);
    key.poll(2999);
    ASSERT_ACTION(Action::Close, key.poll(3000));
    ASSERT_ACTION(Action::None, key.poll(3050));
    ASSERT_ACTION(Action::None, key.release());
}

void test_a_repeated_press_does_not_restart_the_hold()
{
    HoldToClose key;
    key.press(0);
    key.press(2000);
    ASSERT_ACTION(Action::Close, key.poll(3000));
}

void test_hold_spans_the_clock_wrap()
{
    HoldToClose key;
    key.press(0xFFFFFF00u);
    ASSERT_ACTION(Action::None, key.poll(0xFFFFFFFFu));
    ASSERT_ACTION(Action::ShowHint, key.poll(0xFFFFFF00u + 500));
    ASSERT_ACTION(Action::Close, key.poll(0xFFFFFF00u + 3000));
}

void setup()
{
    initializeTestEnvironment();
    UNITY_BEGIN();
    RUN_TEST(test_tap_acts_on_release_only);
    RUN_TEST(test_release_without_a_press_does_nothing);
    RUN_TEST(test_hold_counts_down_once_per_second);
    RUN_TEST(test_release_during_the_hint_hides_it_and_is_not_a_tap);
    RUN_TEST(test_close_comes_once_at_three_seconds);
    RUN_TEST(test_a_repeated_press_does_not_restart_the_hold);
    RUN_TEST(test_hold_spans_the_clock_wrap);
    exit(UNITY_END());
}

void loop() {}
