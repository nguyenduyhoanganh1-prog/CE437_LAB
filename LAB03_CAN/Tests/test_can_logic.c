/**
 * @file  test_can_logic.c
 * @brief Host (PC) unit tests for crc8_j1850 and can_frames.
 *
 * This file is NOT part of the firmware build. Run from the project root:
 *
 *   gcc -std=c11 -Wall -Wextra -Werror -ICore/Inc Tests/test_can_logic.c Core/Src/crc8_j1850.c Core/Src/can_frames.c -o Tests/test_can_logic.exe
 *   Tests/test_can_logic.exe
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "can_frames.h"
#include "crc8_j1850.h"

static uint32_t s_checks;
static uint32_t s_failures;

#define CHECK(cond)                                                     \
    do {                                                                \
        s_checks++;                                                     \
        if (!(cond)) {                                                  \
            s_failures++;                                               \
            printf("  FAIL %s:%d  %s\n", __func__, __LINE__, #cond);    \
        }                                                               \
    } while (0)

/* ---------- CRC-8 SAE J1850 ---------- */

static void test_crc_matches_known_vectors(void)
{
    static const uint8_t ascii[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    static const uint8_t lab[] = {0x2A, 0x0A, 0xA0, 0xA3, 0x22, 0x00, 0xE6};
    static const uint8_t t1[] = {0x12, 0x34, 0x46, 0x00, 0x00, 0x00, 0x00};
    static const uint8_t wrap[] = {0xFF, 0x02, 0x01, 0x00, 0x00, 0x00, 0x00};
    static const uint8_t zero[7] = {0};
    uint8_t crc = 0U;

    CHECK(crc8_j1850_compute(ascii, sizeof(ascii), &crc) == APP_OK);
    CHECK(crc == 0x4BU);
    CHECK(crc8_j1850_compute(lab, sizeof(lab), &crc) == APP_OK);
    CHECK(crc == 0x63U);
    CHECK(crc8_j1850_compute(t1, sizeof(t1), &crc) == APP_OK);
    CHECK(crc == 0xCEU);
    CHECK(crc8_j1850_compute(wrap, sizeof(wrap), &crc) == APP_OK);
    CHECK(crc == 0x19U);
    CHECK(crc8_j1850_compute(zero, sizeof(zero), &crc) == APP_OK);
    CHECK(crc == 0x0AU);
}

static void test_crc_detects_every_single_bit_error(void)
{
    static const uint8_t good[] = {0x12, 0x34, 0x46, 0x00, 0x00, 0x00, 0x00};
    uint8_t expected = 0U;

    CHECK(crc8_j1850_compute(good, sizeof(good), &expected) == APP_OK);

    for (size_t bit = 0U; bit < (sizeof(good) * 8U); bit++) {
        uint8_t bad[sizeof(good)];
        uint8_t crc = 0U;

        memcpy(bad, good, sizeof(good));
        bad[bit / 8U] = (uint8_t)(bad[bit / 8U] ^ (1U << (bit % 8U)));
        CHECK(crc8_j1850_compute(bad, sizeof(bad), &crc) == APP_OK);
        CHECK(crc != expected);
    }
}

static void test_crc_rejects_invalid_arguments(void)
{
    static const uint8_t data[1] = {0};
    uint8_t crc = 0xA5U;

    CHECK(crc8_j1850_compute(NULL, 1U, &crc) == APP_ERR_PARAM);
    CHECK(crc8_j1850_compute(data, 0U, &crc) == APP_ERR_PARAM);
    CHECK(crc8_j1850_compute(data, 1U, NULL) == APP_ERR_PARAM);
    CHECK(crc == 0xA5U); /* Output must stay untouched on error. */
}

/* ---------- 0x0A2 request frame ---------- */

static void test_request_pack_layout(void)
{
    static const uint8_t expected[8] = {0x12, 0x34, 0, 0, 0, 0, 0x03, 0};
    const can_request_t request = {.value0 = 0x12U, .value1 = 0x34U, .counter = 3U};
    can_frame_t frame;

    memset(&frame, 0xFF, sizeof(frame)); /* Stale bytes must be cleared. */
    CHECK(can_frames_pack_request(&request, &frame) == APP_OK);
    CHECK(frame.id == 0x0A2U);
    CHECK(frame.dlc == 8U);
    CHECK(memcmp(frame.data, expected, sizeof(expected)) == 0);
}

static void test_request_counter_is_limited_to_4_bits(void)
{
    const can_request_t request = {.value0 = 0U, .value1 = 0U, .counter = 0x1FU};
    can_frame_t frame = {0};

    CHECK(can_frames_pack_request(&request, &frame) == APP_OK);
    CHECK(frame.data[6] == 0x0FU);
}

static void test_request_round_trip(void)
{
    const can_request_t in = {.value0 = 0xABU, .value1 = 0xCDU, .counter = 0x0FU};
    can_request_t out = {0};
    can_frame_t frame = {0};

    CHECK(can_frames_pack_request(&in, &frame) == APP_OK);
    CHECK(can_frames_unpack_request(&frame, &out) == APP_OK);
    CHECK(out.value0 == in.value0);
    CHECK(out.value1 == in.value1);
    CHECK(out.counter == in.counter);
}

static void test_request_unpack_ignores_upper_counter_nibble(void)
{
    can_frame_t frame = {.id = 0x0A2U, .dlc = 8U, .data = {0}};
    can_request_t out = {0};

    frame.data[6] = 0xF5U;
    CHECK(can_frames_unpack_request(&frame, &out) == APP_OK);
    CHECK(out.counter == 5U);
}

static void test_request_unpack_rejects_bad_frames(void)
{
    can_frame_t wrong_id = {.id = 0x012U, .dlc = 8U, .data = {0}};
    can_frame_t wrong_dlc = {.id = 0x0A2U, .dlc = 7U, .data = {0}};
    can_request_t out = {.value0 = 0x77U, .value1 = 0U, .counter = 0U};

    CHECK(can_frames_unpack_request(&wrong_id, &out) == APP_ERR_ID);
    CHECK(can_frames_unpack_request(&wrong_dlc, &out) == APP_ERR_DLC);
    CHECK(can_frames_unpack_request(NULL, &out) == APP_ERR_PARAM);
    CHECK(can_frames_unpack_request(&wrong_id, NULL) == APP_ERR_PARAM);
    CHECK(out.value0 == 0x77U);
}

/* ---------- 0x012 response frame ---------- */

static void test_response_pack_t1(void)
{
    static const uint8_t expected[8] = {0x12, 0x34, 0x46, 0, 0, 0, 0, 0xCE};
    can_frame_t frame;

    memset(&frame, 0xFF, sizeof(frame));
    CHECK(can_frames_pack_response(0x12U, 0x34U, &frame) == APP_OK);
    CHECK(frame.id == 0x012U);
    CHECK(frame.dlc == 8U);
    CHECK(memcmp(frame.data, expected, sizeof(expected)) == 0);
}

static void test_response_sum_wraps_past_0xff(void)
{
    can_frame_t frame = {0};

    CHECK(can_frames_pack_response(0xFFU, 0x02U, &frame) == APP_OK);
    CHECK(frame.data[2] == 0x01U);
    CHECK(frame.data[7] == 0x19U);
    CHECK(can_frames_pack_response(0xFFU, 0xFFU, &frame) == APP_OK);
    CHECK(frame.data[2] == 0xFEU);
}

static void test_response_verify_accepts_good_frame(void)
{
    can_frame_t frame = {0};
    can_response_check_t check = {0};

    CHECK(can_frames_pack_response(0x12U, 0x34U, &frame) == APP_OK);
    CHECK(can_frames_verify_response(&frame, &check) == APP_OK);
    CHECK(check.sum_ok && check.crc_ok && check.app_ok);
}

static void test_response_verify_wrong_crc_only(void)
{
    can_frame_t frame = {0};
    can_response_check_t check = {0};

    CHECK(can_frames_pack_response(0x12U, 0x34U, &frame) == APP_OK);
    frame.data[7] ^= 0xFFU;
    CHECK(can_frames_verify_response(&frame, &check) == APP_OK);
    CHECK(check.sum_ok);
    CHECK(!check.crc_ok);
    CHECK(!check.app_ok); /* T5: no application ACK. */
}

static void test_response_verify_wrong_sum_with_valid_crc(void)
{
    can_frame_t frame = {0};
    can_response_check_t check = {0};

    CHECK(can_frames_pack_response(0x12U, 0x34U, &frame) == APP_OK);
    frame.data[2] = 0x47U;
    CHECK(crc8_j1850_compute(frame.data, 7U, &frame.data[7]) == APP_OK);
    CHECK(can_frames_verify_response(&frame, &check) == APP_OK);
    CHECK(!check.sum_ok);
    CHECK(check.crc_ok);
    CHECK(!check.app_ok);
}

static void test_response_rejects_bad_arguments(void)
{
    can_frame_t wrong_id = {.id = 0x0A2U, .dlc = 8U, .data = {0}};
    can_frame_t wrong_dlc = {.id = 0x012U, .dlc = 3U, .data = {0}};
    can_response_check_t check = {.sum_ok = true, .crc_ok = true, .app_ok = true};

    CHECK(can_frames_verify_response(&wrong_id, &check) == APP_ERR_ID);
    CHECK(!check.app_ok); /* A stale OK must never survive an error. */
    CHECK(can_frames_verify_response(&wrong_dlc, &check) == APP_ERR_DLC);
    CHECK(can_frames_verify_response(NULL, &check) == APP_ERR_PARAM);
    CHECK(can_frames_verify_response(&wrong_id, NULL) == APP_ERR_PARAM);
    CHECK(can_frames_pack_response(0U, 0U, NULL) == APP_ERR_PARAM);
    CHECK(can_frames_pack_request(NULL, &wrong_id) == APP_ERR_PARAM);
}

/* ---------- 4-bit counter tracking ---------- */

static can_counter_result_t track(can_counter_tracker_t *tracker, uint8_t counter)
{
    can_counter_result_t result = {.status = CAN_COUNTER_REPEAT, .missed = 0xFFU};

    CHECK(can_frames_track_counter(tracker, counter, &result) == APP_OK);
    return result;
}

static void test_counter_sequence_and_wrap(void)
{
    can_counter_tracker_t tracker = {0};

    CHECK(track(&tracker, 0U).status == CAN_COUNTER_FIRST);
    for (uint32_t i = 1U; i <= 40U; i++) { /* Crosses 0xF -> 0 twice. */
        const can_counter_result_t result = track(&tracker, (uint8_t)(i & 0x0FU));
        CHECK(result.status == CAN_COUNTER_OK);
        CHECK(result.missed == 0U);
    }
}

static void test_counter_first_frame_may_be_any_value(void)
{
    can_counter_tracker_t tracker = {0};

    CHECK(track(&tracker, 9U).status == CAN_COUNTER_FIRST);
    CHECK(track(&tracker, 10U).status == CAN_COUNTER_OK);
}

static void test_counter_repeat_gap_and_recovery(void)
{
    can_counter_tracker_t tracker = {0};
    can_counter_result_t result;

    (void)track(&tracker, 3U);
    CHECK(track(&tracker, 3U).status == CAN_COUNTER_REPEAT);

    result = track(&tracker, 6U); /* 4 and 5 were lost. */
    CHECK(result.status == CAN_COUNTER_GAP);
    CHECK(result.missed == 2U);
    CHECK(track(&tracker, 7U).status == CAN_COUNTER_OK);

    (void)track(&tracker, 8U);
    result = track(&tracker, 1U); /* 9..F and 0 were lost across the wrap. */
    CHECK(result.status == CAN_COUNTER_GAP);
    CHECK(result.missed == 8U);
}

static void test_counter_limits_of_4_bits(void)
{
    can_counter_tracker_t tracker = {0};
    can_counter_result_t result;

    (void)track(&tracker, 3U);
    result = track(&tracker, 2U); /* Largest visible gap: 14 frames lost. */
    CHECK(result.status == CAN_COUNTER_GAP);
    CHECK(result.missed == 14U);

    /* Known blind spots: 15 lost looks like a repeat, 16 lost looks OK. */
    CHECK(track(&tracker, (uint8_t)((2U + 16U) & 0x0FU)).status == CAN_COUNTER_REPEAT);
    CHECK(track(&tracker, (uint8_t)((2U + 17U) & 0x0FU)).status == CAN_COUNTER_OK);
}

static void test_counter_rejects_bad_arguments(void)
{
    can_counter_tracker_t tracker = {0};
    can_counter_result_t result = {.status = CAN_COUNTER_REPEAT, .missed = 0xA5U};

    CHECK(can_frames_track_counter(NULL, 0U, &result) == APP_ERR_PARAM);
    CHECK(can_frames_track_counter(&tracker, 0U, NULL) == APP_ERR_PARAM);
    CHECK(can_frames_track_counter(&tracker, 16U, &result) == APP_ERR_PARAM);
    CHECK(!tracker.has_last); /* Rejected input must not change state. */
    CHECK(result.status == CAN_COUNTER_REPEAT);
    CHECK(result.missed == 0xA5U);
}

int main(void)
{
    test_crc_matches_known_vectors();
    test_crc_detects_every_single_bit_error();
    test_crc_rejects_invalid_arguments();
    test_request_pack_layout();
    test_request_counter_is_limited_to_4_bits();
    test_request_round_trip();
    test_request_unpack_ignores_upper_counter_nibble();
    test_request_unpack_rejects_bad_frames();
    test_response_pack_t1();
    test_response_sum_wraps_past_0xff();
    test_response_verify_accepts_good_frame();
    test_response_verify_wrong_crc_only();
    test_response_verify_wrong_sum_with_valid_crc();
    test_response_rejects_bad_arguments();
    test_counter_sequence_and_wrap();
    test_counter_first_frame_may_be_any_value();
    test_counter_repeat_gap_and_recovery();
    test_counter_limits_of_4_bits();
    test_counter_rejects_bad_arguments();

    printf("%lu checks, %lu failures\n", (unsigned long)s_checks, (unsigned long)s_failures);
    return (s_failures == 0U) ? 0 : 1;
}
