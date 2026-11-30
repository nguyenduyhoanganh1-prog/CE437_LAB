/**
 * @file  can_frames.h
 * @brief Payload layout of the Lab 3 CAN frames. Hardware independent (no HAL).
 *
 * 0x0A2 request,  CAN2 -> CAN1, 20 ms: B0=value0, B1=value1, B6[3:0]=counter
 * 0x012 response, CAN1 -> CAN2, 50 ms: B0=value0, B1=value1,
 *                                      B2=(B0+B1) mod 256, B7=CRC-8 of B0..B6
 * All unused bits and bytes are zero.
 */
#ifndef CAN_FRAMES_H
#define CAN_FRAMES_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"

#define CAN_FRAMES_REQUEST_ID         (0x0A2U)
#define CAN_FRAMES_RESPONSE_ID        (0x012U)
#define CAN_FRAMES_REQUEST_PERIOD_MS  (20U)
#define CAN_FRAMES_RESPONSE_PERIOD_MS (50U)
#define CAN_FRAMES_DLC                (8U)
#define CAN_FRAMES_COUNTER_MASK       (0x0FU)

/** Standard 11-bit data frame. */
typedef struct {
    uint16_t id;
    uint8_t dlc;
    uint8_t data[CAN_FRAMES_DLC];
    uint32_t timestamp; /**< Cycle count at reception; not transmitted. */
} can_frame_t;

/** Decoded 0x0A2 payload. */
typedef struct {
    uint8_t value0;
    uint8_t value1;
    uint8_t counter; /**< 4-bit counter, 0..15. */
} can_request_t;

/** Result of checking a 0x012 frame. */
typedef struct {
    bool sum_ok; /**< B2 equals (B0 + B1) mod 256. */
    bool crc_ok; /**< B7 equals CRC-8 of B0..B6. */
    bool app_ok; /**< Application ACK: both checks passed. */
} can_response_check_t;

typedef enum {
    CAN_COUNTER_FIRST = 0, /**< First frame, nothing to compare with. */
    CAN_COUNTER_OK,        /**< Exactly previous + 1, wrapping 15 -> 0. */
    CAN_COUNTER_REPEAT,    /**< Same value as the previous frame. */
    CAN_COUNTER_GAP        /**< One or more frames were skipped. */
} can_counter_status_t;

/** Counter history. Zero-initialize before first use. */
typedef struct {
    bool has_last;
    uint8_t last;
} can_counter_tracker_t;

typedef struct {
    can_counter_status_t status;
    uint8_t missed; /**< Skipped frames, modulo 16. Zero unless GAP. */
} can_counter_result_t;

/**
 * @brief Build a 0x0A2 frame. Only the low 4 bits of the counter are sent.
 *
 * @return APP_OK, or APP_ERR_PARAM on a NULL pointer.
 */
app_error_t can_frames_pack_request(const can_request_t *request, can_frame_t *frame);

/**
 * @brief Validate ID and DLC of a 0x0A2 frame and decode it.
 *
 * @param[out] request Decoded payload. Left untouched on error.
 *
 * @return APP_OK, APP_ERR_PARAM, APP_ERR_ID or APP_ERR_DLC.
 */
app_error_t can_frames_unpack_request(const can_frame_t *frame, can_request_t *request);

/**
 * @brief Build a 0x012 frame including sum and CRC.
 *
 * @return APP_OK, or APP_ERR_PARAM on a NULL pointer.
 */
app_error_t can_frames_pack_response(uint8_t value0, uint8_t value1, can_frame_t *frame);

/**
 * @brief Invert the CRC byte of a 0x012 frame, for fault-injection tests only.
 *
 * @return APP_OK, or APP_ERR_PARAM on a NULL pointer.
 */
app_error_t can_frames_corrupt_crc(can_frame_t *frame);

/**
 * @brief Check sum and CRC of a 0x012 frame.
 *
 * APP_OK only means the checks were carried out; read @p check for the verdict.
 *
 * @param[out] check Verdict. All fields are false on error.
 *
 * @return APP_OK, APP_ERR_PARAM, APP_ERR_ID or APP_ERR_DLC.
 */
app_error_t can_frames_verify_response(const can_frame_t *frame, can_response_check_t *check);

/**
 * @brief Compare a received counter with the previous one and store it.
 *
 * A 4-bit counter cannot reveal the loss of exactly 16 frames (it looks OK) or
 * 15 frames (it looks like a repeat), so pair it with a receive timeout.
 *
 * @param[in,out] tracker Counter history. Left untouched on error.
 * @param[in]     counter Received counter, 0..15.
 * @param[out]    result  Comparison result. Left untouched on error.
 *
 * @return APP_OK, or APP_ERR_PARAM on a NULL pointer or counter above 15.
 */
app_error_t can_frames_track_counter(can_counter_tracker_t *tracker, uint8_t counter,
                                     can_counter_result_t *result);

#endif /* CAN_FRAMES_H */
