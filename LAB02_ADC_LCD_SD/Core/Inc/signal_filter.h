/* Moving average, ADC code -> millivolts, LOW / OK / HIGH with hysteresis.
 *
 * Pure logic, no HAL. */
#ifndef SIGNAL_FILTER_H
#define SIGNAL_FILTER_H

#include <stdint.h>

#define SIGNAL_RAW_MAX       (4095U)
#define SIGNAL_VDDA_MV       (3300U) /* Nominal; not calibrated with VREFINT. */
#define SIGNAL_LOW_MV        (500U)
#define SIGNAL_HIGH_MV       (2800U)
#define SIGNAL_HYSTERESIS_MV (50U)
#define SIGNAL_WINDOW_MAX    (16U)   /* Power of two. */
#define SIGNAL_WINDOW        (8U)    /* 160 ms at 50 Hz. */

typedef enum { SIGNAL_LOW = 0, SIGNAL_OK, SIGNAL_HIGH } signal_level_t;

/* The newest SIGNAL_WINDOW_MAX samples of one channel. */
typedef struct {
    uint16_t sample[SIGNAL_WINDOW_MAX];
    uint32_t count;
} signal_history_t;

/* Forget all samples, for example after a gap in the data. */
void signal_history_reset(signal_history_t *history);

/* Add the newest sample. */
void signal_history_add(signal_history_t *history, uint16_t raw);

/* Rounded mean of the newest @p window samples (1..SIGNAL_WINDOW_MAX).
 *
 * Shortly after a reset the mean uses the samples that exist; none gives 0. */
uint16_t signal_average(const signal_history_t *history, uint32_t window);

/* round(raw * 3300 / 4095). */
uint16_t signal_to_millivolts(uint16_t raw);

/* Rate a voltage. */
signal_level_t signal_rate(signal_level_t previous, uint16_t millivolts, uint16_t hysteresis_mv);

/* "LOW", "OK" or "HIGH". */
const char *signal_level_name(signal_level_t level);

#endif /* SIGNAL_FILTER_H */
