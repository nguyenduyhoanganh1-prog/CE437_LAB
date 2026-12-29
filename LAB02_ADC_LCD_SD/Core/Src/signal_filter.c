/**
 * @file  signal_filter.c
 * @brief Moving average, ADC code -> millivolts, LOW / OK / HIGH with hysteresis.
 */
#include "signal_filter.h"

#include <stddef.h>

#define INDEX_MASK (SIGNAL_WINDOW_MAX - 1U)

_Static_assert((SIGNAL_WINDOW_MAX & INDEX_MASK) == 0U, "History size must be a power of two");

void signal_history_reset(signal_history_t *history)
{
    if (history != NULL) {
        *history = (signal_history_t){0};
    }
}

void signal_history_add(signal_history_t *history, uint16_t raw)
{
    if (history == NULL) {
        return;
    }
    history->sample[history->count & INDEX_MASK] = raw;
    history->count++;
}

uint16_t signal_average(const signal_history_t *history, uint32_t window)
{
    uint32_t sum = 0U;
    uint32_t used = window;

    if ((history == NULL) || (window == 0U) || (window > SIGNAL_WINDOW_MAX) ||
        (history->count == 0U)) {
        return 0U;
    }
    if (used > history->count) {
        used = history->count;
    }
    for (uint32_t i = 1U; i <= used; i++) {
        sum += history->sample[(history->count - i) & INDEX_MASK];
    }
    return (uint16_t)((sum + (used / 2U)) / used);
}

uint16_t signal_to_millivolts(uint16_t raw)
{
    return (uint16_t)((((uint32_t)raw * SIGNAL_VDDA_MV) + (SIGNAL_RAW_MAX / 2U)) / SIGNAL_RAW_MAX);
}

signal_level_t signal_rate(signal_level_t previous, uint16_t millivolts, uint16_t hysteresis_mv)
{
    const uint32_t low = SIGNAL_LOW_MV + ((previous == SIGNAL_LOW) ? hysteresis_mv : 0U);
    const uint32_t high = SIGNAL_HIGH_MV - ((previous == SIGNAL_HIGH) ? hysteresis_mv : 0U);

    if (millivolts < low) {
        return SIGNAL_LOW;
    }
    return (millivolts > high) ? SIGNAL_HIGH : SIGNAL_OK;
}

const char *signal_level_name(signal_level_t level)
{
    switch (level) {
    case SIGNAL_LOW:
        return "LOW";
    case SIGNAL_OK:
        return "OK";
    case SIGNAL_HIGH:
        return "HIGH";
    default:
        return "?";
    }
}
