/**
 * @file  perf.c
 * @brief Execution time of the parts of the program, in CPU cycles (DWT).
 */
#include "perf.h"

#include <stddef.h>

typedef struct {
    volatile uint32_t count;
    volatile uint32_t max;
    volatile uint64_t sum;
} slot_t;

static slot_t s_slots[PERF_COUNT];

static const char *const s_names[PERF_COUNT] = {
    [PERF_CALLBACK] = "adc_callback", [PERF_PROCESS] = "process_block",
    [PERF_LCD_STEP] = "lcd_step",     [PERF_LCD_UPDATE] = "lcd_update",
    [PERF_CSV_LINE] = "csv_line",     [PERF_SYNC] = "f_sync",
    [PERF_LOOP] = "main_loop",
};

void perf_add(perf_id_t id, uint32_t cycles)
{
    slot_t *slot;

    if ((uint32_t)id >= (uint32_t)PERF_COUNT) {
        return;
    }
    slot = &s_slots[id];
    slot->sum += cycles;
    if (cycles > slot->max) {
        slot->max = cycles;
    }
    slot->count++;
}

perf_result_t perf_get(perf_id_t id)
{
    perf_result_t result = {0};
    const slot_t *slot;
    uint64_t sum;

    if ((uint32_t)id >= (uint32_t)PERF_COUNT) {
        return result;
    }
    slot = &s_slots[id];
    do { /* Read again if the interrupt has changed the slot meanwhile. */
        result.count = slot->count;
        result.max = slot->max;
        sum = slot->sum;
    } while (result.count != slot->count);

    if (result.count > 0U) {
        result.average = (uint32_t)(sum / result.count);
    }
    return result;
}

void perf_clear(void)
{
    for (uint32_t i = 0U; i < (uint32_t)PERF_COUNT; i++) {
        s_slots[i].count = 0U;
        s_slots[i].max = 0U;
        s_slots[i].sum = 0U;
    }
}

const char *perf_name(perf_id_t id)
{
    return ((uint32_t)id < (uint32_t)PERF_COUNT) ? s_names[id] : "?";
}
