/**
 * @file  app_lab1.h
 * @brief Lab 1 application: button events -> LED effect, brightness and period.
 *
 *   BTN1 (User, PA1)    short: next effect    double: previous effect
 *                       hold:  LED4 duty +10 % every 200 ms, 100 % -> 0 %
 *   BTN2 (Wake-Up, PA0) short: period +100 ms (max 2000)
 *                       double or hold: period -100 ms (min 100), hold repeats
 *                       every 200 ms
 *   UART 's': status    'l': dense log on/off (test 7)
 */
#ifndef APP_LAB1_H
#define APP_LAB1_H

#include <stdbool.h>
#include <stdint.h>

#include "led_effect.h"

#define APP_LAB1_PERIOD_MIN_MS     (100U)
#define APP_LAB1_PERIOD_MAX_MS     (2000U)
#define APP_LAB1_PERIOD_STEP_MS    (100U)
#define APP_LAB1_PERIOD_DEFAULT_MS (500U)
#define APP_LAB1_DUTY_STEP         (10U)
#define APP_LAB1_DUTY_DEFAULT      (50U)

typedef struct {
    led_effect_id_t effect;
    uint8_t duty_percent;
    uint32_t period_ms;    /**< Time between two LED steps. */
    uint32_t steps;        /**< LED steps since the period last changed. */
    uint32_t interval_min; /**< Shortest measured time between two steps, ms. */
    uint32_t interval_max; /**< Longest measured time between two steps, ms. */
    uint32_t max_loop_ms;  /**< Longest gap between two runs of the main loop. */
} app_lab1_status_t;

/** @brief Reset the application and print the start message. */
void app_lab1_init(uint32_t now_ms);

/** @brief Run one step. Call from the main loop as often as possible. Never blocks. */
void app_lab1_process(uint32_t now_ms);

/** @brief Copy the present state. */
void app_lab1_get_status(app_lab1_status_t *status);

#endif /* APP_LAB1_H */
