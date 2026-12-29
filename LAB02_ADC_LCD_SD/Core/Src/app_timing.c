/**
 * @file  app_timing.c
 * @brief Non-blocking periodic scheduling.
 *
 * All time differences use unsigned subtraction, which stays correct when the
 * tick wraps around.
 */
#include "app_timing.h"

#include <stddef.h>

app_error_t periodic_init(periodic_t *periodic, uint32_t period_ms, uint32_t now_ms)
{
    if ((periodic == NULL) || (period_ms == 0U)) {
        return APP_ERR_PARAM;
    }

    periodic->period_ms = period_ms;
    periodic->last_ms = now_ms;
    periodic->skipped = 0U;
    return APP_OK;
}

bool periodic_is_due(periodic_t *periodic, uint32_t now_ms)
{
    uint32_t periods;

    if ((periodic == NULL) || (periodic->period_ms == 0U)) {
        return false;
    }

    periods = (uint32_t)(now_ms - periodic->last_ms) / periodic->period_ms;
    if (periods == 0U) {
        return false;
    }

    periodic->last_ms += periods * periodic->period_ms;
    periodic->skipped += periods - 1U;
    return true;
}
