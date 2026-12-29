/**
 * @file  test_led_effect.c
 * @brief Host tests of the LED effect state machine.
 */
#include <stddef.h>
#include <string.h>

#include "check.h"
#include "led_effect.h"

static void check_sequence(led_effect_id_t id, const uint8_t *masks, size_t count)
{
    led_effect_t effect;

    led_effect_select(&effect, id);
    for (size_t i = 0U; i < (2U * count); i++) { /* Two rounds: it must wrap. */
        CHECK(led_effect_mask(&effect) == masks[i % count]);
        led_effect_step(&effect);
    }
}

static void test_sequences(void)
{
    check_sequence(LED_EFFECT_RUN, (const uint8_t[]){1U, 2U, 4U, 8U}, 4U);
    check_sequence(LED_EFFECT_BOUNCE, (const uint8_t[]){1U, 2U, 4U, 8U, 4U, 2U}, 6U);
    check_sequence(LED_EFFECT_ALTERNATE, (const uint8_t[]){5U, 10U}, 2U);
    check_sequence(LED_EFFECT_BLINK_ALL, (const uint8_t[]){15U, 0U}, 2U);
}

static void test_order(void)
{
    led_effect_t effect;

    led_effect_select(&effect, LED_EFFECT_RUN);
    for (uint32_t i = 1U; i <= 4U; i++) {
        led_effect_step(&effect);
        led_effect_next(&effect);
        CHECK((uint32_t)effect.id == (i % 4U));
        CHECK(effect.step == 0U);
    }
    led_effect_previous(&effect);
    CHECK(effect.id == LED_EFFECT_BLINK_ALL);
    led_effect_previous(&effect);
    CHECK(effect.id == LED_EFFECT_ALTERNATE);
}

static void test_bad_arguments(void)
{
    led_effect_t effect;

    led_effect_select(&effect, LED_EFFECT_COUNT);
    CHECK(effect.id == LED_EFFECT_RUN);
    led_effect_select(NULL, LED_EFFECT_RUN);
    led_effect_next(NULL);
    led_effect_previous(NULL);
    led_effect_step(NULL);
    CHECK(led_effect_mask(NULL) == 0U);
    CHECK(strcmp(led_effect_name(LED_EFFECT_BOUNCE), "BOUNCE") == 0);
    CHECK(strcmp(led_effect_name(LED_EFFECT_COUNT), "?") == 0);
}

int main(void)
{
    test_sequences();
    test_order();
    test_bad_arguments();
    return check_report();
}
