/**
 * @file  app_timing.c
 * @brief Non-blocking periodic scheduling and period jitter statistics.
 *
 * All time differences use unsigned subtraction, which stays correct when the
 * tick or the cycle counter wraps around.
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

uint32_t periodic_remaining(const periodic_t *periodic, uint32_t now_ms)
{
    uint32_t elapsed;

    if (periodic == NULL) {
        return 0U;
    }

    elapsed = (uint32_t)(now_ms - periodic->last_ms);
    return (elapsed < periodic->period_ms) ? (periodic->period_ms - elapsed) : 0U;
}

app_error_t jitter_init(jitter_t *jitter, uint32_t nominal_us, uint32_t cycles_per_us)
{
    if ((jitter == NULL) || (nominal_us == 0U) || (cycles_per_us == 0U)) {
        return APP_ERR_PARAM;
    }

    *jitter = (jitter_t){.nominal_us = nominal_us, .cycles_per_us = cycles_per_us};
    return APP_OK;
}

static void add_sample(jitter_stats_t *stats, int32_t deviation_us)
{
    if ((stats->samples == 0U) || (deviation_us < stats->min_us)) {
        stats->min_us = deviation_us;
    }
    if ((stats->samples == 0U) || (deviation_us > stats->max_us)) {
        stats->max_us = deviation_us;
    }
    if ((deviation_us > JITTER_LIMIT_US) || (deviation_us < -JITTER_LIMIT_US)) {
        stats->over_limit++;
    }
    stats->last_us = deviation_us;
    stats->samples++;
}

app_error_t jitter_record(jitter_t *jitter, uint32_t now_cycles)
{
    uint32_t period_us;

    if ((jitter == NULL) || (jitter->cycles_per_us == 0U)) {
        return APP_ERR_PARAM;
    }

    if (jitter->has_last) {
        period_us = (uint32_t)(now_cycles - jitter->last_cycles) / jitter->cycles_per_us;
        add_sample(&jitter->stats, (int32_t)period_us - (int32_t)jitter->nominal_us);
    }

    jitter->last_cycles = now_cycles;
    jitter->has_last = true;
    return APP_OK;
}

app_error_t jitter_resync(jitter_t *jitter)
{
    if (jitter == NULL) {
        return APP_ERR_PARAM;
    }

    jitter->has_last = false;
    return APP_OK;
}
