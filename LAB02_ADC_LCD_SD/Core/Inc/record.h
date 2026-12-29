/**
 * @file  record.h
 * @brief The processed measurement shared by LCD, CSV file and UART log.
 */
#ifndef RECORD_H
#define RECORD_H

#include <stddef.h>
#include <stdint.h>

#include "sample_queue.h"
#include "signal_filter.h"

#define RECORD_CSV_HEADER                                                   \
    "t_ms,ch0_raw,ch0_avg,ch0_mV,ch0_status,"                               \
    "ch1_raw,ch1_avg,ch1_mV,ch1_status\r\n"
#define RECORD_CSV_LINE_MAX (80U)

typedef struct {
    uint16_t raw;
    uint16_t average;
    uint16_t millivolts;
    signal_level_t level;
} record_channel_t;

/** One measurement of both channels, every 100 ms. */
typedef struct {
    uint32_t t_ms;
    record_channel_t channel[SAMPLE_CHANNELS];
} record_t;

/**
 * @brief Write one CSV line with line end.
 *
 * @return Length without the final NUL, or 0 if @p size is too small.
 */
size_t record_to_csv(const record_t *record, char *line, size_t size);

#endif /* RECORD_H */
