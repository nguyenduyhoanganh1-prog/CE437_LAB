/* Application logic of both CAN nodes: 20/50 ms schedule and checking.
 *
 * CAN2 sends 0x0A2 every 20 ms. CAN1 stores the newest one and answers with
 * 0x012 every 50 ms. CAN2 verifies sum and CRC of every answer. */
#ifndef APP_CAN_H
#define APP_CAN_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "app_timing.h"
#include "can_frames.h"

#define APP_CAN_DEFAULT_VALUE0      (0x12U)
#define APP_CAN_DEFAULT_VALUE1      (0x34U)
#define APP_CAN_REQUEST_TIMEOUT_MS  (100U) /* Five request periods. */
#define APP_CAN_RESPONSE_TIMEOUT_MS (250U) /* Five response periods. */
#define APP_CAN_RX_HOLD_MS          (90U)  /* Four or five 0x0A2, FIFO holds three. */
#define APP_CAN_SKIP_MAX            (15U)
#define APP_CAN_LOSE_MAX            (50U)

/* Counter faults that CAN2 can simulate in 0x0A2. */
typedef enum {
    APP_CAN_COUNTER_REPEAT = 0,
    APP_CAN_COUNTER_SKIP,
    APP_CAN_COUNTER_LOSE
} app_can_counter_fault_t;

typedef enum {
    APP_CAN_ARB_IDLE = 0,
    APP_CAN_ARB_PENDING,
    APP_CAN_ARB_RUNNING,
    APP_CAN_ARB_PASS,
    APP_CAN_ARB_FAIL,
    APP_CAN_ARB_UNCLEAR
} app_can_arb_state_t;

/* Arbitration test result; times run from the first transmit request. */
typedef struct {
    app_can_arb_state_t state;
    uint32_t runs;
    uint32_t response_us;
    uint32_t request_us;
} app_can_arb_t;

typedef struct {
    can_request_t request;
    can_frame_t response;
    can_response_check_t check;
    can_counter_result_t counter;
    jitter_stats_t jitter;         /* 0x012 period, measured at end of transmission.
                                    * A refused send shows up as a late sample. */
    uint32_t requests_rx;
    uint32_t responses_rx;
    uint32_t counter_gaps;
    uint32_t counter_repeats;
    uint32_t frames_missed;
    uint32_t sum_errors;
    uint32_t crc_errors;
    uint32_t bad_frames;
    uint32_t skipped_periods;
    bool has_request;
    bool has_response;
    bool request_timeout;
    bool response_timeout;
    bool tx_timeout;
    bool crc_fault;
    bool rx_hold;
    app_can_arb_t arbitration;
} app_can_status_t;

/* Reset the application. Call after can_port_init(). */
app_error_t app_can_init(uint32_t now_ms, uint32_t cycles_per_us);

/* Run one non-blocking step. Call as often as possible from the main loop. */
void app_can_process(uint32_t now_ms);

/* Set the two values CAN2 sends from the next 0x0A2 on. */
void app_can_set_values(uint8_t value0, uint8_t value1);

/* Test mode: make CAN1 send a wrong CRC in every 0x012. */
void app_can_set_crc_fault(bool enable);

/* Test mode: disturb the 0x0A2 counter once. */
app_error_t app_can_inject_counter(app_can_counter_fault_t fault, uint8_t n);

/* Test mode: let 0x012 and 0x0A2 compete for the bus once. */
void app_can_start_arbitration(void);

/* Test mode: pause CAN1 reception for APP_CAN_RX_HOLD_MS to force an overrun. */
void app_can_hold_rx(void);

/* Copy the current status. */
app_error_t app_can_get_status(app_can_status_t *status);

#endif /* APP_CAN_H */
