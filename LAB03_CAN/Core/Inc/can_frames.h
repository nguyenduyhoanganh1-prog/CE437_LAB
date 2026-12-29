/* Payload layout of the Lab 3 CAN frames. Hardware independent (no HAL).
 *
 * 0x0A2 request,  CAN2 -> CAN1, 20 ms: B0=value0, B1=value1, B6[3:0]=counter
 * 0x012 response, CAN1 -> CAN2, 50 ms: B0=value0, B1=value1,
 *                                      B2=(B0+B1) mod 256, B7=CRC-8 of B0..B6
 * All unused bits and bytes are zero. */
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

/* Standard 11-bit data frame. */
typedef struct {
    uint16_t id;
    uint8_t dlc;
    uint8_t data[CAN_FRAMES_DLC];
    uint32_t timestamp;
} can_frame_t;

/* Decoded 0x0A2 payload. */
typedef struct {
    uint8_t value0;
    uint8_t value1;
    uint8_t counter;
} can_request_t;

/* Result of checking a 0x012 frame. */
typedef struct {
    bool sum_ok;
    bool crc_ok;
    bool app_ok;
} can_response_check_t;

typedef enum {
    CAN_COUNTER_FIRST = 0,
    CAN_COUNTER_OK,
    CAN_COUNTER_REPEAT,
    CAN_COUNTER_GAP
} can_counter_status_t;

/* Counter history. Zero-initialize before first use. */
typedef struct {
    bool has_last;
    uint8_t last;
} can_counter_tracker_t;

typedef struct {
    can_counter_status_t status;
    uint8_t missed;
} can_counter_result_t;

/* Build a 0x0A2 frame. Only the low 4 bits of the counter are sent. */
app_error_t can_frames_pack_request(const can_request_t *request, can_frame_t *frame);

/* Validate ID and DLC of a 0x0A2 frame and decode it. */
app_error_t can_frames_unpack_request(const can_frame_t *frame, can_request_t *request);

/* Build a 0x012 frame including sum and CRC. */
app_error_t can_frames_pack_response(uint8_t value0, uint8_t value1, can_frame_t *frame);

/* Invert the CRC byte of a 0x012 frame, for fault-injection tests only. */
app_error_t can_frames_corrupt_crc(can_frame_t *frame);

/* Check sum and CRC of a 0x012 frame.
 *
 * APP_OK only means the checks were carried out; read @p check for the verdict. */
app_error_t can_frames_verify_response(const can_frame_t *frame, can_response_check_t *check);

/* Compare a received counter with the previous one and store it.
 *
 * A 4-bit counter cannot reveal the loss of exactly 16 frames (it looks OK) or
 * 15 frames (it looks like a repeat), so pair it with a receive timeout. */
app_error_t can_frames_track_counter(can_counter_tracker_t *tracker, uint8_t counter,
                                     can_counter_result_t *result);

#endif /* CAN_FRAMES_H */
