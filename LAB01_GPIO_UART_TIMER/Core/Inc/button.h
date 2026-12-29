/* Debounce and short / double / hold detection for one push button.
 *
 * Pure logic: the caller samples the pin once per millisecond, so the module
 * needs no HAL and is tested on a PC.
 *
 *   IDLE -press-> PRESSED -release-> WAIT_SECOND -timeout-> SHORT
 *                    |                    |
 *                  500 ms               press
 *                    v                    v
 *                  HOLDING <-500 ms- SECOND_PRESSED -release-> DOUBLE */
#ifndef BUTTON_H
#define BUTTON_H

#include <stdbool.h>
#include <stdint.h>

#define BUTTON_DEBOUNCE_MS    (20U)  /* Samples that must agree, as in the lab sheet. */
#define BUTTON_DOUBLE_GAP_MS  (250U) /* Longest pause between the clicks of a double click. */
#define BUTTON_HOLD_MS        (500U)
#define BUTTON_HOLD_REPEAT_MS (200U)

typedef enum {
    BUTTON_EVENT_NONE = 0,
    BUTTON_EVENT_SHORT,
    BUTTON_EVENT_DOUBLE,
    BUTTON_EVENT_HOLD,
    BUTTON_EVENT_HOLD_END
} button_event_t;

typedef enum {
    BUTTON_IDLE = 0,
    BUTTON_PRESSED,
    BUTTON_WAIT_SECOND,
    BUTTON_SECOND_PRESSED,
    BUTTON_HOLDING
} button_state_t;

typedef struct {
    button_state_t state;
    bool candidate;
    bool stable;
    uint8_t stable_count;
    uint16_t timer_ms;
    uint32_t raw_edges;
    uint32_t presses;
} button_t;

/* Start with the button released. */
void button_init(button_t *button);

/* Process one sample. Call exactly once per millisecond. */
button_event_t button_update(button_t *button, bool pressed);

/* Text for the log. */
const char *button_event_name(button_event_t event);

#endif /* BUTTON_H */
