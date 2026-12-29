/**
 * @file  lab2_app.c
 * @brief Lab 2 application: samples -> filter -> record -> LCD, CSV and UART.
 */
#include "lab2_app.h"

#include <stddef.h>

#include "adc_port.h"
#include "app_timing.h"
#include "diag_log.h"
#include "display_port.h"
#include "dwt_clock.h"
#include "perf.h"
#include "sample_queue.h"
#include "signal_filter.h"
#include "storage_port.h"

#define DATA_PERIOD_MS     (1000U)
#define STATUS_PERIOD_MS   (5000U)
#define HYSTERESIS_MAX_MV  (400U)
#define WINDOW_SMALL       (4U)
#define WINDOW_MEDIUM      (8U)
#define WINDOW_LARGE       (16U)
#define US_PER_MS          (1000U)
#define TENTHS             (10U)

typedef struct {
    signal_history_t history;
    signal_level_t level;
    uint32_t level_changes; /* To compare the thresholds with and without hysteresis. */
} channel_t;

static channel_t s_channels[SAMPLE_CHANNELS];
static record_t s_record;
static bool s_has_record;
static uint32_t s_frames;        /* Frames since the last record. */
static uint32_t s_next_sequence; /* Expected number of the next block. */
static uint32_t s_window;
static uint16_t s_hysteresis_mv;
static uint32_t s_load_ms;
static bool s_trace;
static bool s_lcd_reported;
static bool s_lcd_failure_reported;
static uint32_t s_reported_drops;
static storage_status_t s_reported_storage;
static periodic_t s_data_timer;
static periodic_t s_status_timer;

void lab2_app_init(uint32_t now_ms)
{
    for (uint32_t i = 0U; i < SAMPLE_CHANNELS; i++) {
        s_channels[i] = (channel_t){.level = SIGNAL_OK};
    }
    s_has_record = false;
    s_frames = 0U;
    s_next_sequence = 1U;
    s_window = SIGNAL_WINDOW;
    s_hysteresis_mv = SIGNAL_HYSTERESIS_MV;
    s_load_ms = 0U;
    s_trace = false;
    s_lcd_reported = false;
    s_lcd_failure_reported = false;
    s_reported_drops = 0U;
    s_reported_storage = (storage_status_t){.state = STORAGE_STOPPED};
    (void)periodic_init(&s_data_timer, DATA_PERIOD_MS, now_ms);
    (void)periodic_init(&s_status_timer, STATUS_PERIOD_MS, now_ms);
}

/* ---------- Processing of the samples ---------- */

static void rate_channel(uint32_t index, uint16_t raw, record_channel_t *result)
{
    channel_t *channel = &s_channels[index];
    signal_level_t level;

    result->raw = raw;
    result->average = signal_average(&channel->history, s_window);
    result->millivolts = signal_to_millivolts(result->average);
    level = signal_rate(channel->level, result->millivolts, s_hysteresis_mv);
    if (level != channel->level) {
        channel->level_changes++;
        diag_log("LEVEL", "ch%lu %s -> %s mV=%u", (unsigned long)index,
                 signal_level_name(channel->level), signal_level_name(level),
                 (unsigned)result->millivolts);
        channel->level = level;
    }
    result->level = level;
}

/* Test T8: a main loop that is too slow. The DMA keeps filling the queue. */
static void waste_time(void)
{
    const uint32_t cycles = s_load_ms * US_PER_MS * dwt_clock_cycles_per_us();
    const uint32_t start = dwt_clock_cycles();

    while ((uint32_t)(dwt_clock_cycles() - start) < cycles) {
    }
}

static void finish_record(const uint16_t frame[SAMPLE_CHANNELS], uint32_t t_ms, uint32_t now_ms)
{
    s_record.t_ms = t_ms;
    for (uint32_t i = 0U; i < SAMPLE_CHANNELS; i++) {
        rate_channel(i, frame[i], &s_record.channel[i]);
    }
    s_has_record = true;
    display_port_show_record(&s_record, now_ms);
    storage_port_write(&s_record);
    if (s_load_ms > 0U) {
        waste_time();
    }
}

static void trace_frame(const uint16_t frame[SAMPLE_CHANNELS], uint32_t t_ms)
{
    const signal_history_t *history = &s_channels[0].history;

    diag_log("TRACE", "%lu %u %u %u %u", (unsigned long)t_ms, (unsigned)frame[0],
             (unsigned)signal_average(history, WINDOW_SMALL),
             (unsigned)signal_average(history, WINDOW_MEDIUM),
             (unsigned)signal_average(history, WINDOW_LARGE));
}

static void process_block(const sample_block_t *block, uint32_t now_ms)
{
    if (block->sequence != s_next_sequence) {
        /* Samples are missing: old and new values must not be averaged together. */
        for (uint32_t i = 0U; i < SAMPLE_CHANNELS; i++) {
            signal_history_reset(&s_channels[i].history);
        }
        s_frames = 0U;
    }
    s_next_sequence = block->sequence + 1U;

    for (uint32_t f = 0U; f < SAMPLE_BLOCK_FRAMES; f++) {
        const uint32_t age_ms = (SAMPLE_BLOCK_FRAMES - 1U - f) * LAB2_FRAME_PERIOD_MS;
        const uint32_t t_ms = block->t_ms - age_ms;

        for (uint32_t i = 0U; i < SAMPLE_CHANNELS; i++) {
            signal_history_add(&s_channels[i].history, block->frame[f][i]);
        }
        if (s_trace) {
            trace_frame(block->frame[f], t_ms);
        }
        s_frames++;
        if (s_frames >= LAB2_FRAMES_PER_ROW) {
            s_frames = 0U;
            finish_record(block->frame[f], t_ms, now_ms);
        }
    }
}

/* ---------- Reports ---------- */

static const char *storage_text(storage_state_t state)
{
    switch (state) {
    case STORAGE_OK:
        return "OK";
    case STORAGE_STOPPED:
        return "STOP";
    default:
        return "ERR";
    }
}

static void log_data(void)
{
    const record_channel_t *ch0 = &s_record.channel[0];
    const record_channel_t *ch1 = &s_record.channel[1];

    diag_log("DATA", "t=%lu ch0 raw=%u avg=%u mV=%u state=%s | ch1 raw=%u avg=%u mV=%u state=%s",
             (unsigned long)s_record.t_ms, (unsigned)ch0->raw, (unsigned)ch0->average,
             (unsigned)ch0->millivolts, signal_level_name(ch0->level), (unsigned)ch1->raw,
             (unsigned)ch1->average, (unsigned)ch1->millivolts, signal_level_name(ch1->level));
}

void lab2_app_log_status(void)
{
    storage_status_t storage;

    storage_port_get_status(&storage);
    diag_log("STAT", "sd=%s rows=%lu qdrop=%lu adc_err=%lu | rows_lost=%lu queue_max=%lu/%u "
             "chg0=%lu chg1=%lu log_drop=%lu",
             storage_text(storage.state), (unsigned long)storage.rows,
             (unsigned long)sample_queue_dropped(), (unsigned long)adc_port_errors(),
             (unsigned long)storage.rows_lost, (unsigned long)sample_queue_high_water(),
             (unsigned)SAMPLE_QUEUE_BLOCKS, (unsigned long)s_channels[0].level_changes,
             (unsigned long)s_channels[1].level_changes, (unsigned long)diag_log_dropped());
}

void lab2_app_log_perf(void)
{
    const uint32_t cycles_per_us = dwt_clock_cycles_per_us();

    for (uint32_t i = 0U; i < (uint32_t)PERF_COUNT; i++) {
        const perf_result_t result = perf_get((perf_id_t)i);
        const uint32_t average = (uint32_t)(((uint64_t)result.average * TENTHS) / cycles_per_us);
        const uint32_t max = (uint32_t)(((uint64_t)result.max * TENTHS) / cycles_per_us);

        diag_log("PERF", "%-13s n=%lu avg=%lu.%lu us max=%lu.%lu us", perf_name((perf_id_t)i),
                 (unsigned long)result.count, (unsigned long)(average / TENTHS),
                 (unsigned long)(average % TENTHS), (unsigned long)(max / TENTHS),
                 (unsigned long)(max % TENTHS));
    }
}

/* Report changes once; the periodic lines repeat the present state. */
static void report_storage(const storage_status_t *storage)
{
    if (storage->errors != s_reported_storage.errors) {
        diag_log("SD", "ERR %s | FatFs code=%u %s | retry in %u s", storage->action,
                 (unsigned)storage->code, storage_port_code_name(storage->code),
                 (unsigned)(STORAGE_RETRY_MS / US_PER_MS));
    }
    if (storage->state != s_reported_storage.state) {
        if (storage->state == STORAGE_OK) {
            diag_log("SD", "mount OK | file=%s", STORAGE_FILE_NAME);
        } else if (storage->state == STORAGE_STOPPED) {
            diag_log("SD", "stopped | file closed, the card may be removed");
        }
    }
    s_reported_storage = *storage;
}

static void report_events(void)
{
    const uint32_t drops = sample_queue_dropped();

    if (!s_lcd_reported && display_port_is_ready()) {
        s_lcd_reported = true;
        diag_log("LCD", "init OK | graph=160 points");
    }
    if (!s_lcd_failure_reported && display_port_has_failed()) {
        s_lcd_failure_reported = true;
        diag_log("LCD", "ERR SPI");
    }
    if (drops != s_reported_drops) {
        diag_log("WARN", "queue full | lost %lu frames, qdrop=%lu",
                 (unsigned long)((drops - s_reported_drops) * SAMPLE_BLOCK_FRAMES),
                 (unsigned long)drops);
        s_reported_drops = drops;
    }
}

void lab2_app_process(uint32_t now_ms)
{
    sample_block_t block;
    storage_status_t storage;

    if (sample_queue_pop(&block)) {
        const uint32_t start = dwt_clock_cycles();

        process_block(&block, now_ms);
        perf_add(PERF_PROCESS, dwt_clock_cycles() - start);
    }

    storage_port_get_status(&storage);
    report_storage(&storage);
    report_events();
    display_port_show_status(&storage, sample_queue_dropped(), adc_port_errors());

    if (periodic_is_due(&s_data_timer, now_ms) && s_has_record) {
        log_data();
    }
    if (periodic_is_due(&s_status_timer, now_ms)) {
        lab2_app_log_status();
    }
}

/* ---------- Settings ---------- */

bool lab2_app_get_record(record_t *record)
{
    if ((record == NULL) || !s_has_record) {
        return false;
    }
    *record = s_record;
    return true;
}

app_error_t lab2_app_set_window(uint32_t samples)
{
    if ((samples != WINDOW_SMALL) && (samples != WINDOW_MEDIUM) && (samples != WINDOW_LARGE)) {
        return APP_ERR_PARAM;
    }
    s_window = samples;
    return APP_OK;
}

app_error_t lab2_app_set_hysteresis(uint32_t millivolts)
{
    if (millivolts > HYSTERESIS_MAX_MV) {
        return APP_ERR_PARAM;
    }
    s_hysteresis_mv = (uint16_t)millivolts;
    return APP_OK;
}

app_error_t lab2_app_set_load(uint32_t ms_per_record)
{
    if (ms_per_record > LAB2_LOAD_MAX_MS) {
        return APP_ERR_PARAM;
    }
    s_load_ms = ms_per_record;
    return APP_OK;
}

void lab2_app_set_trace(bool on)
{
    s_trace = on;
}
