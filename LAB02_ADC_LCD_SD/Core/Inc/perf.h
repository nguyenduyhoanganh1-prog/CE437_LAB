/**
 * @file  perf.h
 * @brief Execution time of the parts of the program, in CPU cycles (DWT).
 */
#ifndef PERF_H
#define PERF_H

#include <stdint.h>

typedef enum {
    PERF_CALLBACK = 0, /**< DMA half / full callback. */
    PERF_PROCESS,      /**< Filter and rating of one block. */
    PERF_LCD_STEP,     /**< One call of the display, CPU time only. */
    PERF_LCD_UPDATE,   /**< New values given until all of them are on the glass. */
    PERF_CSV_LINE,     /**< Format and f_write of one line. */
    PERF_SYNC,         /**< f_sync. */
    PERF_LOOP,         /**< One run of the main loop. */
    PERF_COUNT
} perf_id_t;

typedef struct {
    uint32_t count;
    uint32_t average; /**< Cycles. */
    uint32_t max;     /**< Cycles. */
} perf_result_t;

/** @brief Add one measurement. An id must always be used from the same context. */
void perf_add(perf_id_t id, uint32_t cycles);

/** @brief Read the statistics; safe while the callback keeps measuring. */
perf_result_t perf_get(perf_id_t id);

/** @brief Start again. A callback that interrupts this may leave one old value. */
void perf_clear(void);

/** @brief Text for the log. */
const char *perf_name(perf_id_t id);

#endif /* PERF_H */
