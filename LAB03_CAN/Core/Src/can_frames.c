/**
 * @file  can_frames.c
 * @brief Packing, unpacking and checking of the Lab 3 CAN frames.
 */
#include "can_frames.h"

#include <stddef.h>
#include <string.h>

#include "crc8_j1850.h"

#define BYTE_VALUE0   (0U)
#define BYTE_VALUE1   (1U)
#define BYTE_SUM      (2U)
#define BYTE_COUNTER  (6U)
#define BYTE_CRC      (7U)
#define CRC_SPAN      (BYTE_CRC) /* CRC covers bytes 0..6. */
#define SUM_BYTE_MASK (0x00FFU)

static app_error_t check_header(const can_frame_t *frame, uint16_t expected_id)
{
    if (frame->id != expected_id) {
        return APP_ERR_ID;
    }
    if (frame->dlc != CAN_FRAMES_DLC) {
        return APP_ERR_DLC;
    }
    return APP_OK;
}

/* Keep only the low 8 bits of the 16-bit sum, as the lab specifies. */
static uint8_t sum_mod_256(uint8_t value0, uint8_t value1)
{
    const uint16_t sum = (uint16_t)((uint16_t)value0 + (uint16_t)value1);

    return (uint8_t)(sum & SUM_BYTE_MASK);
}

app_error_t can_frames_pack_request(const can_request_t *request, can_frame_t *frame)
{
    if ((request == NULL) || (frame == NULL)) {
        return APP_ERR_PARAM;
    }

    (void)memset(frame, 0, sizeof(*frame));
    frame->id = CAN_FRAMES_REQUEST_ID;
    frame->dlc = CAN_FRAMES_DLC;
    frame->data[BYTE_VALUE0] = request->value0;
    frame->data[BYTE_VALUE1] = request->value1;
    frame->data[BYTE_COUNTER] = (uint8_t)(request->counter & CAN_FRAMES_COUNTER_MASK);
    return APP_OK;
}

app_error_t can_frames_unpack_request(const can_frame_t *frame, can_request_t *request)
{
    app_error_t err;

    if ((frame == NULL) || (request == NULL)) {
        return APP_ERR_PARAM;
    }

    err = check_header(frame, CAN_FRAMES_REQUEST_ID);
    if (err != APP_OK) {
        return err;
    }

    request->value0 = frame->data[BYTE_VALUE0];
    request->value1 = frame->data[BYTE_VALUE1];
    request->counter = (uint8_t)(frame->data[BYTE_COUNTER] & CAN_FRAMES_COUNTER_MASK);
    return APP_OK;
}

app_error_t can_frames_pack_response(uint8_t value0, uint8_t value1, can_frame_t *frame)
{
    if (frame == NULL) {
        return APP_ERR_PARAM;
    }

    (void)memset(frame, 0, sizeof(*frame));
    frame->id = CAN_FRAMES_RESPONSE_ID;
    frame->dlc = CAN_FRAMES_DLC;
    frame->data[BYTE_VALUE0] = value0;
    frame->data[BYTE_VALUE1] = value1;
    frame->data[BYTE_SUM] = sum_mod_256(value0, value1);
    return crc8_j1850_compute(frame->data, CRC_SPAN, &frame->data[BYTE_CRC]);
}

app_error_t can_frames_corrupt_crc(can_frame_t *frame)
{
    if (frame == NULL) {
        return APP_ERR_PARAM;
    }

    frame->data[BYTE_CRC] = (uint8_t)~frame->data[BYTE_CRC];
    return APP_OK;
}

app_error_t can_frames_verify_response(const can_frame_t *frame, can_response_check_t *check)
{
    app_error_t err;
    uint8_t expected_crc = 0U;

    if (check == NULL) {
        return APP_ERR_PARAM;
    }
    (void)memset(check, 0, sizeof(*check)); /* Fail safe: default to "not OK". */

    if (frame == NULL) {
        return APP_ERR_PARAM;
    }

    err = check_header(frame, CAN_FRAMES_RESPONSE_ID);
    if (err != APP_OK) {
        return err;
    }

    err = crc8_j1850_compute(frame->data, CRC_SPAN, &expected_crc);
    if (err != APP_OK) {
        return err;
    }

    check->sum_ok = (frame->data[BYTE_SUM] ==
                     sum_mod_256(frame->data[BYTE_VALUE0], frame->data[BYTE_VALUE1]));
    check->crc_ok = (frame->data[BYTE_CRC] == expected_crc);
    check->app_ok = (check->sum_ok && check->crc_ok);
    return APP_OK;
}

app_error_t can_frames_track_counter(can_counter_tracker_t *tracker, uint8_t counter,
                                     can_counter_result_t *result)
{
    uint8_t step;

    if ((tracker == NULL) || (result == NULL) || (counter > CAN_FRAMES_COUNTER_MASK)) {
        return APP_ERR_PARAM;
    }

    /* Distance from the previous counter, modulo 16. */
    step = (uint8_t)((uint8_t)(counter - tracker->last) & CAN_FRAMES_COUNTER_MASK);
    result->missed = 0U;

    if (!tracker->has_last) {
        result->status = CAN_COUNTER_FIRST;
    } else if (step == 0U) {
        result->status = CAN_COUNTER_REPEAT;
    } else if (step == 1U) {
        result->status = CAN_COUNTER_OK;
    } else {
        result->status = CAN_COUNTER_GAP;
        result->missed = (uint8_t)(step - 1U);
    }

    tracker->last = counter;
    tracker->has_last = true;
    return APP_OK;
}
