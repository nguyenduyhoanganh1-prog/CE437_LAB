/**
 * @file  app_timing.h
 * @brief Non-blocking periodic scheduling and period jitter statistics.
 *
 * Pure logic: the caller supplies the time, so it can be tested on a PC.
 */
#ifndef APP_TIMING_H
#define APP_TIMING_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"

#define JITTER_LIMIT_US (1000) /* Lab target: +/-1 ms. */

/** Periodic event in milliseconds. */
typedef struct {
    uint32_t period_ms;
    uint32_t last_ms;
    uint32_t skipped; /**< Periods lost because the caller polled too late. */
} periodic_t;

/** Deviation of the measured period from the nominal one, in microseconds. */
typedef struct {
    uint32_t samples;
    int32_t last_us;
    int32_t min_us;
    int32_t max_us;
    uint32_t over_limit; /**< Samples outside +/-JITTER_LIMIT_US. */
} jitter_stats_t;

typedef struct {
    uint32_t nominal_us;
    uint32_t cycles_per_us;
    uint32_t last_cycles;
    bool has_last;
    jitter_stats_t stats;
} jitter_t;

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

/**
 * @brief Milliseconds until the event is due, 0 if it is due already or on NULL.
 */
uint32_t periodic_remaining(const periodic_t *periodic, uint32_t now_ms);

/**
 * @brief Prepare a jitter measurement.
 *
 * @return APP_OK, or APP_ERR_PARAM on NULL or a zero argument.
 */
app_error_t jitter_init(jitter_t *jitter, uint32_t nominal_us, uint32_t cycles_per_us);

/**
 * @brief Record one event. The first event only sets the reference.
 *
 * Events must be less than one cycle-counter wrap apart (25 s at 168 MHz);
 * call jitter_resync() after a longer pause.
 *
 * @return APP_OK, or APP_ERR_PARAM on NULL.
 */
app_error_t jitter_record(jitter_t *jitter, uint32_t now_cycles);

/**
 * @brief Forget the reference; statistics are kept.
 *
 * @return APP_OK, or APP_ERR_PARAM on NULL.
 */
app_error_t jitter_resync(jitter_t *jitter);

#endif /* APP_TIMING_H */
