/**
 * @file  led_effect.h
 * @brief State machine of the four LED effects. Pure logic.
 *
 * The state is (effect, step). led_effect_step() moves to the next step and
 * led_effect_mask() tells which LEDs are on, bit 0 = LED1 ... bit 3 = LED4.
 */
#ifndef LED_EFFECT_H
#define LED_EFFECT_H

#include <stdint.h>

typedef enum {
    LED_EFFECT_RUN = 0,   /**< 1 2 3 4 1 ... */
    LED_EFFECT_BOUNCE,    /**< 1 2 3 4 3 2 1 ... */
    LED_EFFECT_ALTERNATE, /**< 1+3, then 2+4. */
    LED_EFFECT_BLINK_ALL, /**< All on, all off. */
    LED_EFFECT_COUNT
} led_effect_id_t;

typedef struct {
    led_effect_id_t id;
    uint8_t step;
} led_effect_t;

/** @brief Select an effect and start at its first step. Bad values select RUN. */
void led_effect_select(led_effect_t *effect, led_effect_id_t id);

/** @brief Next effect in the list; the last one is followed by the first. */
void led_effect_next(led_effect_t *effect);

/** @brief Previous effect in the list; the first one is preceded by the last. */
void led_effect_previous(led_effect_t *effect);

/** @brief Go to the next step of the present effect. */
void led_effect_step(led_effect_t *effect);

/** @brief LEDs that are on in the present step. */
uint8_t led_effect_mask(const led_effect_t *effect);

/** @brief Text for the log. */
const char *led_effect_name(led_effect_id_t id);

#endif /* LED_EFFECT_H */
