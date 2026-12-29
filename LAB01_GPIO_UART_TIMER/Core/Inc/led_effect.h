/* State machine of the four LED effects. Pure logic.
 *
 * The state is (effect, step). led_effect_step() moves to the next step and
 * led_effect_mask() tells which LEDs are on, bit 0 = LED1 ... bit 3 = LED4. */
#ifndef LED_EFFECT_H
#define LED_EFFECT_H

#include <stdint.h>

typedef enum {
    LED_EFFECT_RUN = 0,
    LED_EFFECT_BOUNCE,
    LED_EFFECT_ALTERNATE,
    LED_EFFECT_BLINK_ALL,
    LED_EFFECT_COUNT
} led_effect_id_t;

typedef struct {
    led_effect_id_t id;
    uint8_t step;
} led_effect_t;

/* Select an effect and start at its first step. Bad values select RUN. */
void led_effect_select(led_effect_t *effect, led_effect_id_t id);

/* Next effect in the list; the last one is followed by the first. */
void led_effect_next(led_effect_t *effect);

/* Previous effect in the list; the first one is preceded by the last. */
void led_effect_previous(led_effect_t *effect);

/* Go to the next step of the present effect. */
void led_effect_step(led_effect_t *effect);

/* LEDs that are on in the present step. */
uint8_t led_effect_mask(const led_effect_t *effect);

/* Text for the log. */
const char *led_effect_name(led_effect_id_t id);

#endif /* LED_EFFECT_H */
