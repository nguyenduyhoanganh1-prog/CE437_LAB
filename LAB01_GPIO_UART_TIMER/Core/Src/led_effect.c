/**
 * @file  led_effect.c
 * @brief State machine of the four LED effects.
 */
#include "led_effect.h"

#include <stddef.h>

#define STEPS_MAX (6U)

typedef struct {
    const char *name;
    uint8_t step_count;
    uint8_t mask[STEPS_MAX];
} effect_table_t;

/* One row per effect: adding an effect needs no new code. */
static const effect_table_t s_effects[LED_EFFECT_COUNT] = {
    [LED_EFFECT_RUN]       = {"RUN",       4U, {0x1U, 0x2U, 0x4U, 0x8U}},
    [LED_EFFECT_BOUNCE]    = {"BOUNCE",    6U, {0x1U, 0x2U, 0x4U, 0x8U, 0x4U, 0x2U}},
    [LED_EFFECT_ALTERNATE] = {"ALTERNATE", 2U, {0x5U, 0xAU}},
    [LED_EFFECT_BLINK_ALL] = {"BLINK_ALL", 2U, {0xFU, 0x0U}},
};

void led_effect_select(led_effect_t *effect, led_effect_id_t id)
{
    if (effect == NULL) {
        return;
    }
    effect->id = ((uint32_t)id < (uint32_t)LED_EFFECT_COUNT) ? id : LED_EFFECT_RUN;
    effect->step = 0U;
}

void led_effect_next(led_effect_t *effect)
{
    if (effect != NULL) {
        led_effect_select(effect, (led_effect_id_t)(((uint32_t)effect->id + 1U) %
                                                    (uint32_t)LED_EFFECT_COUNT));
    }
}

void led_effect_previous(led_effect_t *effect)
{
    if (effect != NULL) {
        led_effect_select(effect, (led_effect_id_t)(((uint32_t)effect->id +
                                                     (uint32_t)LED_EFFECT_COUNT - 1U) %
                                                    (uint32_t)LED_EFFECT_COUNT));
    }
}

void led_effect_step(led_effect_t *effect)
{
    if (effect != NULL) {
        effect->step = (uint8_t)((effect->step + 1U) % s_effects[effect->id].step_count);
    }
}

uint8_t led_effect_mask(const led_effect_t *effect)
{
    return (effect != NULL) ? s_effects[effect->id].mask[effect->step] : 0U;
}

const char *led_effect_name(led_effect_id_t id)
{
    return ((uint32_t)id < (uint32_t)LED_EFFECT_COUNT) ? s_effects[id].name : "?";
}
