/**
 * @file  test_button.c
 * @brief Host tests of the debounce and the short / double / hold detection.
 */
#include <stddef.h>

#include "button.h"
#include "check.h"

static button_t s_button;
static uint32_t s_events[5]; /* Indexed by button_event_t. */

static void reset(void)
{
    button_init(&s_button);
    for (size_t i = 0U; i < 5U; i++) {
        s_events[i] = 0U;
    }
}

static void hold_level(bool pressed, uint32_t ms)
{
    for (uint32_t i = 0U; i < ms; i++) {
        s_events[button_update(&s_button, pressed)]++;
    }
}

/* A real key: the contact opens and closes every 1..3 ms before it settles. */
static void bounce(bool final_level)
{
    for (uint32_t i = 0U; i < 4U; i++) {
        hold_level(!final_level, 1U + (i % 3U));
        hold_level(final_level, 1U + ((i + 1U) % 3U));
    }
}

static void check_events(uint32_t shorts, uint32_t doubles, uint32_t holds, uint32_t ends)
{
    CHECK(s_events[BUTTON_EVENT_SHORT] == shorts);
    CHECK(s_events[BUTTON_EVENT_DOUBLE] == doubles);
    CHECK(s_events[BUTTON_EVENT_HOLD] == holds);
    CHECK(s_events[BUTTON_EVENT_HOLD_END] == ends);
}

static void test_glitch_is_ignored(void)
{
    reset();
    hold_level(true, BUTTON_DEBOUNCE_MS - 1U);
    hold_level(false, 1000U);
    check_events(0U, 0U, 0U, 0U);
    CHECK(s_button.presses == 0U);
    CHECK(s_button.raw_edges == 2U);
}

static void test_short_with_bounce(void)
{
    reset();
    bounce(true);
    hold_level(true, 100U);
    bounce(false);
    hold_level(false, 1000U);
    check_events(1U, 0U, 0U, 0U);
    CHECK(s_button.presses == 1U);
    CHECK(s_button.raw_edges > 2U);
}

static void test_double(void)
{
    reset();
    hold_level(true, 80U);
    hold_level(false, 120U);
    hold_level(true, 80U);
    hold_level(false, 1000U);
    check_events(0U, 1U, 0U, 0U);
}

static void test_two_slow_clicks_are_two_shorts(void)
{
    reset();
    for (uint32_t i = 0U; i < 2U; i++) {
        hold_level(true, 80U);
        hold_level(false, BUTTON_DOUBLE_GAP_MS + 50U);
    }
    check_events(2U, 0U, 0U, 0U);
}

static void test_hold_repeats(void)
{
    reset();
    /* The press is accepted after the debounce time; then 500, 700, 900 ms. */
    hold_level(true, BUTTON_DEBOUNCE_MS + BUTTON_HOLD_MS + (2U * BUTTON_HOLD_REPEAT_MS) + 50U);
    hold_level(false, 1000U);
    check_events(0U, 0U, 3U, 1U);
}

static void test_just_below_hold_is_short(void)
{
    reset();
    hold_level(true, BUTTON_HOLD_MS - 10U);
    hold_level(false, 1000U);
    check_events(1U, 0U, 0U, 0U);
}

static void test_click_then_hold(void)
{
    reset();
    hold_level(true, 80U);
    hold_level(false, 100U);
    hold_level(true, BUTTON_DEBOUNCE_MS + BUTTON_HOLD_MS + BUTTON_HOLD_REPEAT_MS + 50U);
    hold_level(false, 1000U);
    check_events(1U, 0U, 1U, 1U);
}

/* Ten very fast presses with bounce: exactly ten accepted presses, no more. */
static void test_fast_presses(void)
{
    reset();
    for (uint32_t i = 0U; i < 10U; i++) {
        bounce(true);
        hold_level(true, 60U);
        bounce(false);
        hold_level(false, 60U);
    }
    hold_level(false, 1000U);
    CHECK(s_button.presses == 10U);
    check_events(0U, 5U, 0U, 0U);
}

static void test_null_and_names(void)
{
    button_init(NULL);
    CHECK(button_update(NULL, true) == BUTTON_EVENT_NONE);
    CHECK(button_event_name(BUTTON_EVENT_SHORT)[0] == 'S');
    CHECK(button_event_name(BUTTON_EVENT_DOUBLE)[0] == 'D');
    CHECK(button_event_name(BUTTON_EVENT_HOLD)[4] == '\0');
    CHECK(button_event_name(BUTTON_EVENT_HOLD_END)[4] == '_');
    CHECK(button_event_name(BUTTON_EVENT_NONE)[0] == 'N');
}

int main(void)
{
    test_glitch_is_ignored();
    test_short_with_bounce();
    test_double();
    test_two_slow_clicks_are_two_shorts();
    test_hold_repeats();
    test_just_below_hold_is_short();
    test_click_then_hold();
    test_fast_presses();
    test_null_and_names();
    return check_report();
}
