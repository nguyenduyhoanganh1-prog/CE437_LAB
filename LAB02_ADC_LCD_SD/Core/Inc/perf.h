/* Execution time of the parts of the program, in CPU cycles (DWT). */
#ifndef PERF_H
#define PERF_H

#include <stdint.h>

typedef enum {
    PERF_CALLBACK = 0,
    PERF_PROCESS,
    PERF_LCD_STEP,
    PERF_LCD_UPDATE,
    PERF_CSV_LINE,
    PERF_SYNC,
    PERF_LOOP,
    PERF_COUNT
} perf_id_t;

typedef struct {
    uint32_t count;
    uint32_t average;
    uint32_t max;
} perf_result_t;

/* Add one measurement. An id must always be used from the same context. */
void perf_add(perf_id_t id, uint32_t cycles);

/* Read the statistics; safe while the callback keeps measuring. */
perf_result_t perf_get(perf_id_t id);

/* Start again. A callback that interrupts this may leave one old value. */
void perf_clear(void);

/* Text for the log. */
const char *perf_name(perf_id_t id);

#endif /* PERF_H */
