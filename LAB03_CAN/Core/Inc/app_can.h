/**
 * @file  app_can.h
 * @brief Application logic of both CAN nodes: 20/50 ms schedule and checking.
 *
 * CAN2 sends 0x0A2 every 20 ms. CAN1 stores the newest one and answers with
 * 0x012 every 50 ms. CAN2 verifies sum and CRC of every answer.
 */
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

/** Counter faults that CAN2 can simulate in 0x0A2. */
typedef enum {
    APP_CAN_COUNTER_REPEAT = 0, /**< Send the previous counter once more. */
    APP_CAN_COUNTER_SKIP,       /**< Jump ahead by n, 1..APP_CAN_SKIP_MAX. */
    APP_CAN_COUNTER_LOSE        /**< Do not send n frames, 1..APP_CAN_LOSE_MAX. */
} app_can_counter_fault_t;

typedef enum {
    APP_CAN_ARB_IDLE = 0,
    APP_CAN_ARB_PENDING, /**< Waiting for a quiet moment in the schedule. */
    APP_CAN_ARB_RUNNING,
    APP_CAN_ARB_PASS,   /**< 0x012 was received before 0x0A2. */
    APP_CAN_ARB_FAIL,   /**< 0x0A2 was received before 0x012. */
    APP_CAN_ARB_UNCLEAR /**< The two frames did not really compete. */
} app_can_arb_state_t;

/** Arbitration test result; times run from the first transmit request. */
typedef struct {
    app_can_arb_state_t state;
    uint32_t runs; /**< Finished tests. */
    uint32_t response_us;
    uint32_t request_us;
} app_can_arb_t;

typedef struct {
    can_request_t request;         /**< Newest 0x0A2 received by CAN1. */
    can_frame_t response;          /**< Newest 0x012 queued by CAN1. */
    can_response_check_t check;    /**< Verdict on the newest 0x012 seen by CAN2. */
    can_counter_result_t counter;  /**< Result for the newest 0x0A2 counter. */
    jitter_stats_t jitter;         /**< 0x012 period, measured at end of transmission.
                                        A refused send shows up as a late sample. */
    uint32_t requests_rx;          /**< Valid 0x0A2 frames received by CAN1. */
    uint32_t responses_rx;         /**< 0x012 frames checked by CAN2. */
    uint32_t counter_gaps;         /**< Number of counter gaps. */
    uint32_t counter_repeats;      /**< Number of repeated counters. */
    uint32_t frames_missed;        /**< Frames missing in all gaps together. */
    uint32_t sum_errors;
    uint32_t crc_errors;
    uint32_t bad_frames;           /**< Frames with a wrong ID or DLC. */
    uint32_t skipped_periods;      /**< Send times missed by a slow main loop. */
    bool has_request;              /**< CAN1 has received at least one 0x0A2. */
    bool has_response;             /**< CAN2 has checked at least one 0x012. */
    bool request_timeout;          /**< No 0x0A2 recently, or never since start. */
    bool response_timeout;         /**< No 0x012 recently, or never since start. */
    bool tx_timeout;               /**< CAN1 has finished no transmission recently. */
    bool crc_fault;                /**< Test mode: CAN1 sends a wrong CRC. */
    bool rx_hold;                  /**< Test mode: CAN1 reception is paused. */
    app_can_arb_t arbitration;     /**< Arbitration test. */
} app_can_status_t;

/**
 * @brief Reset the application. Call after can_port_init().
 *
 * @param now_ms        Current time in milliseconds.
 * @param cycles_per_us Resolution of the transmit timestamps.
 *
 * @return APP_OK or APP_ERR_PARAM.
 */
app_error_t app_can_init(uint32_t now_ms, uint32_t cycles_per_us);

/**
 * @brief Run one non-blocking step. Call as often as possible from the main loop.
 */
void app_can_process(uint32_t now_ms);

/** @brief Set the two values CAN2 sends from the next 0x0A2 on. */
void app_can_set_values(uint8_t value0, uint8_t value1);

/** @brief Test mode: make CAN1 send a wrong CRC in every 0x012. */
void app_can_set_crc_fault(bool enable);

/**
 * @brief Test mode: disturb the 0x0A2 counter once.
 *
 * @return APP_OK, or APP_ERR_PARAM when @p n is out of range.
 */
app_error_t app_can_inject_counter(app_can_counter_fault_t fault, uint8_t n);

/** @brief Test mode: let 0x012 and 0x0A2 compete for the bus once. */
void app_can_start_arbitration(void);

/** @brief Test mode: pause CAN1 reception for APP_CAN_RX_HOLD_MS to force an overrun. */
void app_can_hold_rx(void);

/**
 * @brief Copy the current status.
 *
 * @return APP_OK, or APP_ERR_PARAM on NULL.
 */
app_error_t app_can_get_status(app_can_status_t *status);

#endif /* APP_CAN_H */
