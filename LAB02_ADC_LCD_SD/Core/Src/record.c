/**
 * @file  record.c
 * @brief CSV form of the processed measurement.
 */
#include "record.h"

#include <stdio.h>

size_t record_to_csv(const record_t *record, char *line, size_t size)
{
    const record_channel_t *ch0;
    const record_channel_t *ch1;
    int length;

    if ((record == NULL) || (line == NULL) || (size == 0U)) {
        return 0U;
    }
    ch0 = &record->channel[0];
    ch1 = &record->channel[1];
    length = snprintf(line, size, "%lu,%u,%u,%u,%s,%u,%u,%u,%s\r\n", (unsigned long)record->t_ms,
                      (unsigned)ch0->raw, (unsigned)ch0->average, (unsigned)ch0->millivolts,
                      signal_level_name(ch0->level), (unsigned)ch1->raw, (unsigned)ch1->average,
                      (unsigned)ch1->millivolts, signal_level_name(ch1->level));
    return ((length > 0) && ((size_t)length < size)) ? (size_t)length : 0U;
}
