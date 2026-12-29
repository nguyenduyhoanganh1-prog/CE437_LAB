/**
 * @file  lab2_app.h
 * @brief Lab 2 application: samples -> filter -> record -> LCD, CSV and UART.
 *
 * Every 20 ms frame goes through the filter. Every fifth frame gives one
 * record_t, and this single record is what LCD, card and log show.
 */
#ifndef LAB2_APP_H
#define LAB2_APP_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "record.h"
#include "sample_queue.h"

#define LAB2_FRAME_PERIOD_MS  (20U) /* 50 Hz. */
#define LAB2_FRAMES_PER_ROW   (5U)  /* One record every 100 ms. */
#define LAB2_LOAD_MAX_MS      (500U)

/** @brief Clear all data. Call once, before the ADC is started. */
void lab2_app_init(uint32_t now_ms);

/** @brief One run: at most one block of samples, then the periodic logs. */
void lab2_app_process(uint32_t now_ms);

/** @brief Newest record. @return false if there is none yet. */
bool lab2_app_get_record(record_t *record);

/** @brief Average over 4, 8 or 16 samples. */
app_error_t lab2_app_set_window(uint32_t samples);

/** @brief Hysteresis of the levels in mV, 0 = off, at most 400. */
app_error_t lab2_app_set_hysteresis(uint32_t millivolts);

/** @brief Test T8: waste this many milliseconds per record, 0 = off. */
app_error_t lab2_app_set_load(uint32_t ms_per_record);

/** @brief Log raw value and the averages of 4, 8 and 16 samples of every frame. */
void lab2_app_set_trace(bool on);

/** @brief Write the [STAT] line now. */
void lab2_app_log_status(void);

/** @brief Write the measured execution times. */
void lab2_app_log_perf(void);

#endif /* LAB2_APP_H */
