/**
 * @file  button.c
 * @brief Debounce and short / double / hold detection for one push button.
 */
#include "button.h"

#include <stddef.h>

typedef enum { EDGE_NONE = 0, EDGE_PRESS, EDGE_RELEASE } edge_t;

/* Accept a new level only after BUTTON_DEBOUNCE_MS equal samples. */
static edge_t debounce(button_t *button, bool pressed)
{
    if (pressed != button->candidate) {
        button->candidate = pressed;
        button->stable_count = 0U;
        button->raw_edges++;
        return EDGE_NONE;
    }
    if (button->stable_count < BUTTON_DEBOUNCE_MS) {
        button->stable_count++;
    }
    if ((button->stable_count < BUTTON_DEBOUNCE_MS) || (button->candidate == button->stable)) {
        return EDGE_NONE;
    }

    button->stable = button->candidate;
    if (button->stable) {
        button->presses++;
        return EDGE_PRESS;
    }
    return EDGE_RELEASE;
}

static void enter(button_t *button, button_state_t state)
{
    button->state = state;
    button->timer_ms = 0U;
}

static button_event_t run_state(button_t *button, edge_t edge)
{
    button->timer_ms++;

    switch (button->state) {
    case BUTTON_IDLE:
        button->timer_ms = 0U;
        if (edge == EDGE_PRESS) {
            enter(button, BUTTON_PRESSED);
        }
        break;

    case BUTTON_PRESSED:
        if (edge == EDGE_RELEASE) {
            enter(button, BUTTON_WAIT_SECOND);
        } else if (button->timer_ms >= BUTTON_HOLD_MS) {
            enter(button, BUTTON_HOLDING);
            return BUTTON_EVENT_HOLD;
        }
        break;

    case BUTTON_WAIT_SECOND:
        if (edge == EDGE_PRESS) {
            enter(button, BUTTON_SECOND_PRESSED);
        } else if (button->timer_ms >= BUTTON_DOUBLE_GAP_MS) {
            enter(button, BUTTON_IDLE);
            return BUTTON_EVENT_SHORT;
        }
        break;

    case BUTTON_SECOND_PRESSED:
        if (edge == EDGE_RELEASE) {
            enter(button, BUTTON_IDLE);
            return BUTTON_EVENT_DOUBLE;
        }
        if (button->timer_ms >= BUTTON_HOLD_MS) {
            /* Click, then hold: report the click now, the hold 200 ms later. */
            enter(button, BUTTON_HOLDING);
            return BUTTON_EVENT_SHORT;
        }
        break;

    case BUTTON_HOLDING:
        if (edge == EDGE_RELEASE) {
            enter(button, BUTTON_IDLE);
            return BUTTON_EVENT_HOLD_END;
        }
        if (button->timer_ms >= BUTTON_HOLD_REPEAT_MS) {
            button->timer_ms = 0U;
            return BUTTON_EVENT_HOLD;
        }
        break;

    default:
        enter(button, BUTTON_IDLE);
        break;
    }
    return BUTTON_EVENT_NONE;
}

void button_init(button_t *button)
{
    if (button != NULL) {
        *button = (button_t){0};
    }
}

button_event_t button_update(button_t *button, bool pressed)
{
    if (button == NULL) {
        return BUTTON_EVENT_NONE;
    }
    return run_state(button, debounce(button, pressed));
}

const char *button_event_name(button_event_t event)
{
    switch (event) {
    case BUTTON_EVENT_SHORT:
        return "SHORT";
    case BUTTON_EVENT_DOUBLE:
        return "DOUBLE";
    case BUTTON_EVENT_HOLD:
        return "HOLD";
    case BUTTON_EVENT_HOLD_END:
        return "HOLD_END";
    default:
        return "NONE";
    }
}
