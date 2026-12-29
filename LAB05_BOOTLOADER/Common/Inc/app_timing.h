/**
 * @file  app_timing.h
 * @brief Non-blocking periodic scheduling.
 *
 * Pure logic: the caller supplies the time, so it can be tested on a PC.
 */
#ifndef APP_TIMING_H
#define APP_TIMING_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"

/** Periodic event in milliseconds. */
typedef struct {
    uint32_t period_ms;
    uint32_t last_ms;
    uint32_t skipped; /**< Periods lost because the caller polled too late. */
} periodic_t;

/**
 * @brief Start a periodic event. The first one is due one period after @p now_ms.
 *
 * @return APP_OK, or APP_ERR_PARAM on NULL or a zero period.
 */
app_error_t periodic_init(periodic_t *periodic, uint32_t period_ms, uint32_t now_ms);

/**
 * @brief Tell whether the event is due, and advance it if so.
 *
 * The reference moves by whole periods, so delays do not accumulate. After a
 * long stall only one event is reported and the lost ones are counted.
 *
 * @return true once per period; false otherwise or on NULL.
 */
bool periodic_is_due(periodic_t *periodic, uint32_t now_ms);

#endif /* APP_TIMING_H */
