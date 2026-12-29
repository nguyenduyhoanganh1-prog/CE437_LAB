/**
 * @file  test_can_tp.c
 * @brief Host (PC) unit tests for can_tp. NOT part of the firmware build.
 *
 * Run all host tests from the project root with: sh Tests/run_tests.sh
 */
#include <string.h>

#include "can_tp.h"
#include "check.h"

#define TIMEOUT    (100U)
#define EVENTS_MAX (64U)
#define FRAMES_MAX (16U)

typedef struct {
    uint8_t frames[FRAMES_MAX][8];
    uint32_t frame_count;
    can_tp_event_t events[EVENTS_MAX];
    uint32_t event_count;
    uint8_t pdu[CAN_TP_PDU_MAX]; /* Copy of the last complete message. */
    app_error_t send_result;
} side_t;

static can_tp_t tp;
static side_t side;

static app_error_t fake_send(void *context, const uint8_t data[CAN_FRAME_DLC_MAX])
{
    side_t *s = context;

    if (s->send_result == APP_OK) {
        memcpy(s->frames[s->frame_count % FRAMES_MAX], data, 8U);
        s->frame_count++;
    }
    return s->send_result;
}

static void fake_notify(void *context, const can_tp_event_t *event)
{
    side_t *s = context;

    s->events[s->event_count % EVENTS_MAX] = *event;
    s->event_count++;
    if (event->pdu != NULL) {
        memcpy(s->pdu, event->pdu, event->length);
    }
}

static can_tp_config_t config_of(side_t *s)
{
    return (can_tp_config_t){.send = fake_send, .notify = fake_notify, .context = s,
                             .block_size = 8U, .st_min_ms = 25U, .timeout_ms = TIMEOUT};
}

static void setup(void)
{
    const can_tp_config_t config = config_of(&side);

    memset(&side, 0, sizeof(side));
    CHECK(can_tp_init(&tp, &config) == APP_OK);
}

static bool frame_is(const side_t *s, uint32_t index, const uint8_t expected[8])
{
    return (s->frame_count > index) && (memcmp(s->frames[index], expected, 8U) == 0);
}

/* Event counted from the end: 0 is the newest one. */
static can_tp_event_t event_back(uint32_t back)
{
    const can_tp_event_t none = {.kind = CAN_TP_EVENT_IGNORED};

    return (side.event_count > back) ? side.events[(side.event_count - 1U - back) % EVENTS_MAX]
                                     : none;
}

static can_tp_event_t last_event(void)
{
    return event_back(0U);
}

static uint32_t count_events(can_tp_event_kind_t kind)
{
    uint32_t count = 0U;

    for (uint32_t i = 0U; i < side.event_count; i++) {
        count += (side.events[i].kind == kind) ? 1U : 0U;
    }
    return count;
}

static void receive(const uint8_t data[8], uint32_t now)
{
    can_tp_receive(&tp, data, 8U, now);
}

/* ---------- Byte sequences printed in the lab sheet ---------- */

static const uint8_t s_lab_pdu[9] = {0x2E, 0xF0, 0x02, 0xD0, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5};
static const uint8_t s_lab_ff[8] = {0x10, 0x09, 0x2E, 0xF0, 0x02, 0xD0, 0xD1, 0xD2};
static const uint8_t s_lab_fc[8] = {0x30, 0x08, 0x19, 0x55, 0x55, 0x55, 0x55, 0x55};
static const uint8_t s_lab_cf[8] = {0x21, 0xD3, 0xD4, 0xD5, 0x55, 0x55, 0x55, 0x55};

static void test_lab_example_sender(void)
{
    setup();
    CHECK(can_tp_send(&tp, s_lab_pdu, sizeof(s_lab_pdu), 0U) == APP_OK);
    can_tp_process(&tp, 0U);
    CHECK(frame_is(&side, 0U, s_lab_ff));
    can_tp_process(&tp, 10U);
    CHECK(side.frame_count == 1U); /* Waits for Flow Control. */
    receive(s_lab_fc, 11U);
    CHECK(last_event().kind == CAN_TP_EVENT_FC_RECEIVED);
    CHECK((last_event().block_size == 8U) && (last_event().st_min == 0x19U));
    can_tp_process(&tp, 11U);
    CHECK(frame_is(&side, 1U, s_lab_cf));
    CHECK(side.frame_count == 2U);
    CHECK(last_event().kind == CAN_TP_EVENT_TX_DONE);
    CHECK(last_event().length == 9U);
}

static void test_lab_example_receiver(void)
{
    setup();
    receive(s_lab_ff, 0U);
    CHECK(last_event().kind == CAN_TP_EVENT_RX_FIRST);
    CHECK((last_event().length == 9U) && (last_event().done == 6U));
    can_tp_process(&tp, 0U);
    CHECK(frame_is(&side, 0U, s_lab_fc));
    CHECK(count_events(CAN_TP_EVENT_RX_COMPLETE) == 0U); /* Not before all 9 bytes. */
    receive(s_lab_cf, 2U);
    CHECK(event_back(1U).kind == CAN_TP_EVENT_RX_SEGMENT);
    CHECK((event_back(1U).sn == 1U) && (event_back(1U).done == 9U));
    CHECK(last_event().kind == CAN_TP_EVENT_RX_COMPLETE);
    CHECK(last_event().length == 9U);
    CHECK(memcmp(side.pdu, s_lab_pdu, sizeof(s_lab_pdu)) == 0);
}

/* ---------- Single Frame ---------- */

static void test_single_frame_is_padded(void)
{
    const uint8_t pdu[3] = {0x22, 0xF0, 0x01};
    const uint8_t sf[8] = {0x03, 0x22, 0xF0, 0x01, 0x55, 0x55, 0x55, 0x55};

    setup();
    CHECK(can_tp_send(&tp, pdu, sizeof(pdu), 0U) == APP_OK);
    CHECK(can_tp_send(&tp, pdu, sizeof(pdu), 0U) == APP_ERR_BUSY);
    can_tp_process(&tp, 0U);
    CHECK(frame_is(&side, 0U, sf));
    CHECK(last_event().kind == CAN_TP_EVENT_TX_DONE);
    CHECK(can_tp_send(&tp, pdu, sizeof(pdu), 1U) == APP_OK); /* Free again. */
}

static void test_single_frame_reception_ignores_padding(void)
{
    const uint8_t sf[8] = {0x03, 0x22, 0xF0, 0x01, 0x55, 0x55, 0x55, 0x55};

    setup();
    receive(sf, 0U);
    CHECK(last_event().kind == CAN_TP_EVENT_RX_SINGLE);
    CHECK(last_event().length == 3U);
    CHECK(memcmp(side.pdu, &sf[1], 3U) == 0);
}

static void test_short_dlc_is_accepted_only_if_the_payload_fits(void)
{
    const uint8_t sf[8] = {0x03, 0x22, 0xF0, 0x01};

    setup();
    can_tp_receive(&tp, sf, 4U, 0U);
    CHECK(last_event().kind == CAN_TP_EVENT_RX_SINGLE);
    can_tp_receive(&tp, sf, 3U, 0U);
    CHECK(last_event().kind == CAN_TP_EVENT_IGNORED);
    CHECK(last_event().error == CAN_TP_ERR_BAD_FRAME);
    can_tp_receive(&tp, sf, 0U, 0U);
    CHECK(last_event().error == CAN_TP_ERR_BAD_FRAME);
    CHECK(side.event_count == 3U);
}

static void test_malformed_frames_are_ignored(void)
{
    static const uint8_t bad[][8] = {
        {0x00, 0x22, 0xF0, 0x01}, /* SF, length 0. */
        {0x08, 0x22, 0xF0, 0x01}, /* SF, length 8. */
        {0x10, 0x07, 0x22, 0xF0}, /* FF, length that fits in a Single Frame. */
        {0x10, 0x00, 0x22, 0xF0}, /* FF, 32-bit length escape, not supported. */
        {0x40, 0x00, 0x00, 0x00}, /* Unknown PCI type. */
        {0xF1, 0x00, 0x00, 0x00},
    };

    setup();
    for (uint32_t i = 0U; i < (sizeof(bad) / sizeof(bad[0])); i++) {
        receive(bad[i], 0U);
        CHECK(last_event().kind == CAN_TP_EVENT_IGNORED);
        CHECK(last_event().error == CAN_TP_ERR_BAD_FRAME);
    }
    can_tp_process(&tp, 0U);
    CHECK(side.frame_count == 0U); /* No Flow Control for garbage. */
}

/* ---------- All lengths, both ends connected ---------- */

static void connect_and_transfer(size_t length)
{
    static can_tp_t sender;
    static can_tp_t receiver;
    static side_t a;
    static side_t b;
    const can_tp_config_t config_a = config_of(&a);
    const can_tp_config_t config_b = config_of(&b);
    uint8_t pdu[CAN_TP_PDU_MAX];
    uint32_t to_b = 0U;
    uint32_t to_a = 0U;
    uint32_t last_cf_ms = 0U;

    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    for (size_t i = 0U; i < length; i++) {
        pdu[i] = (uint8_t)(0xA0U + i);
    }
    CHECK(can_tp_init(&sender, &config_a) == APP_OK);
    CHECK(can_tp_init(&receiver, &config_b) == APP_OK);
    CHECK(can_tp_send(&sender, pdu, length, 0U) == APP_OK);

    for (uint32_t now = 0U; now < 400U; now++) {
        can_tp_process(&sender, now);
        while (to_b < a.frame_count) {
            if ((a.frames[to_b][0] >> 4U) == 2U) { /* STmin: at least 25 full ms apart. */
                CHECK((to_b < 2U) || ((now - last_cf_ms) > 25U));
                last_cf_ms = now;
            }
            can_tp_receive(&receiver, a.frames[to_b], 8U, now);
            to_b++;
        }
        can_tp_process(&receiver, now);
        while (to_a < b.frame_count) {
            can_tp_receive(&sender, b.frames[to_a], 8U, now);
            to_a++;
        }
    }

    CHECK(a.events[a.event_count - 1U].kind == CAN_TP_EVENT_TX_DONE);
    CHECK(b.events[b.event_count - 1U].length == length);
    CHECK(memcmp(b.pdu, pdu, length) == 0);
    CHECK(b.events[b.event_count - 1U].kind ==
          ((length <= 7U) ? CAN_TP_EVENT_RX_SINGLE : CAN_TP_EVENT_RX_COMPLETE));
    CHECK(b.frame_count == ((length <= 7U) ? 0U : 1U)); /* One FC, or none. */
}

static void test_every_length_survives_the_round_trip(void)
{
    for (size_t length = 1U; length <= CAN_TP_PDU_MAX; length++) {
        connect_and_transfer(length);
    }
}

static void test_length_limits_of_send(void)
{
    const uint8_t pdu[CAN_TP_PDU_MAX + 1U] = {0};

    setup();
    CHECK(can_tp_send(&tp, pdu, 0U, 0U) == APP_ERR_PARAM);
    CHECK(can_tp_send(&tp, pdu, CAN_TP_PDU_MAX + 1U, 0U) == APP_ERR_PARAM);
    CHECK(can_tp_send(&tp, NULL, 3U, 0U) == APP_ERR_PARAM);
    CHECK(can_tp_send(NULL, pdu, 3U, 0U) == APP_ERR_PARAM);
}

/* ---------- Receiver errors ---------- */

static const uint8_t s_ff20[8] = {0x10, 0x14, 0x2E, 0xF0, 0x02, 1, 2, 3};

static void test_wrong_sn_cancels_reception(void)
{
    const uint8_t cf2[8] = {0x22, 4, 5, 6, 0x55, 0x55, 0x55, 0x55};

    setup();
    receive(s_lab_ff, 0U);
    can_tp_process(&tp, 0U);
    receive(cf2, 1U);
    CHECK(last_event().kind == CAN_TP_EVENT_RX_ERROR);
    CHECK(last_event().error == CAN_TP_ERR_WRONG_SN);
    CHECK((last_event().sn == 2U) && (last_event().expected_sn == 1U));
    CHECK((last_event().done == 6U) && (last_event().length == 9U));
    receive(s_lab_cf, 2U); /* The right frame is too late now. */
    CHECK(last_event().kind == CAN_TP_EVENT_IGNORED);
    CHECK(last_event().error == CAN_TP_ERR_UNEXPECTED);
    CHECK(count_events(CAN_TP_EVENT_RX_COMPLETE) == 0U);
}

static void test_missing_cf_times_out(void)
{
    setup();
    receive(s_lab_ff, 1000U);
    can_tp_process(&tp, 1000U);
    can_tp_process(&tp, 1000U + TIMEOUT - 1U);
    CHECK(last_event().kind == CAN_TP_EVENT_FC_SENT);
    can_tp_process(&tp, 1000U + TIMEOUT);
    CHECK(last_event().kind == CAN_TP_EVENT_RX_ERROR);
    CHECK(last_event().error == CAN_TP_ERR_NO_CF);
    CHECK(last_event().done == 6U);
}

static void test_timeout_across_tick_wrap(void)
{
    const uint32_t start = UINT32_MAX - 10U;

    setup();
    receive(s_lab_ff, start);
    can_tp_process(&tp, start);
    can_tp_process(&tp, start + TIMEOUT - 1U);
    CHECK(count_events(CAN_TP_EVENT_RX_ERROR) == 0U);
    can_tp_process(&tp, start + TIMEOUT);
    CHECK(count_events(CAN_TP_EVENT_RX_ERROR) == 1U);
}

static void test_too_long_message_is_refused_with_overflow(void)
{
    const uint8_t ff[8] = {0x10, CAN_TP_PDU_MAX + 1U, 1, 2, 3, 4, 5, 6};
    const uint8_t ff_max[8] = {0x1F, 0xFF, 1, 2, 3, 4, 5, 6};
    const uint8_t fc[8] = {0x32, 0x08, 0x19, 0x55, 0x55, 0x55, 0x55, 0x55};

    setup();
    receive(ff, 0U);
    CHECK(last_event().kind == CAN_TP_EVENT_RX_ERROR);
    CHECK(last_event().error == CAN_TP_ERR_TOO_LONG);
    can_tp_process(&tp, 0U);
    CHECK(frame_is(&side, 0U, fc));
    receive(ff_max, 1U);
    CHECK(last_event().error == CAN_TP_ERR_TOO_LONG);
    CHECK(last_event().length == 4095U);
}

static void test_short_last_segment_is_rejected(void)
{
    setup();
    receive(s_lab_ff, 0U);
    can_tp_process(&tp, 0U);
    can_tp_receive(&tp, s_lab_cf, 3U, 1U); /* Two data bytes, three are missing. */
    CHECK(last_event().kind == CAN_TP_EVENT_RX_ERROR);
    CHECK(last_event().error == CAN_TP_ERR_BAD_FRAME);
}

static void test_new_message_replaces_the_old_one(void)
{
    const uint8_t sf[8] = {0x03, 0x22, 0xF0, 0x01, 0x55, 0x55, 0x55, 0x55};

    setup();
    receive(s_lab_ff, 0U);
    can_tp_process(&tp, 0U);
    receive(sf, 1U);
    CHECK(event_back(1U).kind == CAN_TP_EVENT_RX_ERROR);
    CHECK(event_back(1U).error == CAN_TP_ERR_INTERRUPTED);
    CHECK(last_event().kind == CAN_TP_EVENT_RX_SINGLE);

    receive(s_lab_ff, 2U);
    can_tp_process(&tp, 2U);
    receive(s_lab_ff, 3U);
    CHECK(event_back(1U).error == CAN_TP_ERR_INTERRUPTED);
    CHECK(last_event().kind == CAN_TP_EVENT_RX_FIRST);
}

static void test_receiver_sends_fc_after_every_block(void)
{
    const uint8_t cf1[8] = {0x21, 4, 5, 6, 7, 8, 9, 10};
    const uint8_t cf2[8] = {0x22, 11, 12, 13, 14, 15, 16, 17};
    can_tp_config_t config = config_of(&side);

    memset(&side, 0, sizeof(side));
    config.block_size = 1U;
    CHECK(can_tp_init(&tp, &config) == APP_OK);
    receive(s_ff20, 0U);
    can_tp_process(&tp, 0U);
    receive(cf1, 1U);
    can_tp_process(&tp, 1U);
    CHECK(side.frame_count == 2U);
    receive(cf2, 2U);
    can_tp_process(&tp, 2U);
    CHECK(side.frame_count == 2U); /* Complete: no further Flow Control. */
    CHECK(last_event().kind == CAN_TP_EVENT_RX_COMPLETE);
}

/* ---------- Sender errors and flow control ---------- */

static void start_long_message(void)
{
    const uint8_t pdu[CAN_TP_PDU_MAX] = {0x2E};

    setup();
    CHECK(can_tp_send(&tp, pdu, sizeof(pdu), 0U) == APP_OK);
    can_tp_process(&tp, 0U);
    CHECK(side.frame_count == 1U);
}

static void test_missing_fc_times_out(void)
{
    start_long_message();
    can_tp_process(&tp, TIMEOUT - 1U);
    CHECK(count_events(CAN_TP_EVENT_TX_ERROR) == 0U);
    can_tp_process(&tp, TIMEOUT);
    CHECK(last_event().kind == CAN_TP_EVENT_TX_ERROR);
    CHECK(last_event().error == CAN_TP_ERR_NO_FC);
    CHECK(side.frame_count == 1U);
}

static void check_bad_fc(uint8_t pci, can_tp_error_t error)
{
    const uint8_t fc[8] = {pci, 0, 0, 0x55, 0x55, 0x55, 0x55, 0x55};

    start_long_message();
    receive(fc, 1U);
    CHECK(last_event().kind == CAN_TP_EVENT_TX_ERROR);
    CHECK(last_event().error == error);
    can_tp_process(&tp, 2U);
    CHECK(side.frame_count == 1U);
}

static void test_fc_other_than_continue_cancels(void)
{
    check_bad_fc(0x31U, CAN_TP_ERR_FC_WAIT);
    check_bad_fc(0x32U, CAN_TP_ERR_FC_OVERFLOW);
    check_bad_fc(0x33U, CAN_TP_ERR_FC_INVALID);
}

static void test_truncated_fc_is_ignored(void)
{
    start_long_message();
    can_tp_receive(&tp, s_lab_fc, 2U, 1U);
    CHECK(last_event().kind == CAN_TP_EVENT_IGNORED);
    can_tp_process(&tp, 1U);
    CHECK(side.frame_count == 1U);
}

static void test_fc_without_transmission_is_ignored(void)
{
    setup();
    receive(s_lab_fc, 0U);
    CHECK(last_event().kind == CAN_TP_EVENT_IGNORED);
    CHECK(last_event().error == CAN_TP_ERR_UNEXPECTED);
}

static void test_sender_respects_block_size_and_gap(void)
{
    const uint8_t fc[8] = {0x30, 2, 10, 0x55, 0x55, 0x55, 0x55, 0x55};

    start_long_message(); /* 32 bytes: FF + 4 CF. */
    receive(fc, 1U);
    can_tp_process(&tp, 1U);
    CHECK(side.frame_count == 2U); /* The first one needs no gap. */
    can_tp_process(&tp, 11U);
    CHECK(side.frame_count == 2U); /* Might be only 9.x ms after the previous one. */
    can_tp_process(&tp, 12U);
    CHECK(side.frame_count == 3U);
    can_tp_process(&tp, 50U);
    CHECK(side.frame_count == 3U); /* Block finished: waits for the next FC. */
    receive(fc, 51U);
    can_tp_process(&tp, 51U);
    can_tp_process(&tp, 62U);
    CHECK(side.frame_count == 5U);
    CHECK(side.frames[1][0] == 0x21U);
    CHECK(side.frames[4][0] == 0x24U);
    CHECK(last_event().kind == CAN_TP_EVENT_TX_DONE);
}

/* The second segment must come after wait_ms, not at wait_ms. */
static void check_st_min(uint8_t raw, uint32_t wait_ms)
{
    const uint8_t fc[8] = {0x30, 0, raw, 0x55, 0x55, 0x55, 0x55, 0x55};

    start_long_message();
    receive(fc, 0U);
    can_tp_process(&tp, 0U);
    can_tp_process(&tp, wait_ms);
    CHECK(side.frame_count == 2U);
    can_tp_process(&tp, wait_ms + 1U);
    CHECK(side.frame_count == 3U);
}

static void test_st_min_encoding(void)
{
    check_st_min(0x19U, 25U);
    check_st_min(0x7FU, 127U);
    check_st_min(0xF1U, 1U); /* 100 us, rounded up to the tick. */
    check_st_min(0xF9U, 1U);
    check_st_min(0x80U, 127U); /* Reserved values mean the longest gap. */
    check_st_min(0xFAU, 127U);
}

static void test_st_min_zero_sends_without_gap(void)
{
    const uint8_t fc[8] = {0x30, 0, 0, 0x55, 0x55, 0x55, 0x55, 0x55};

    start_long_message();
    receive(fc, 0U);
    for (uint32_t i = 0U; i < 4U; i++) {
        can_tp_process(&tp, 0U);
    }
    CHECK(side.frame_count == 5U);
    CHECK(last_event().kind == CAN_TP_EVENT_TX_DONE);
}

/* ---------- Driver busy or dead ---------- */

static void test_busy_driver_is_retried(void)
{
    const uint8_t pdu[2] = {0x27, 0x01};

    setup();
    side.send_result = APP_ERR_BUSY;
    CHECK(can_tp_send(&tp, pdu, sizeof(pdu), 0U) == APP_OK);
    can_tp_process(&tp, 0U);
    can_tp_process(&tp, 50U);
    CHECK(side.event_count == 0U);
    side.send_result = APP_OK;
    can_tp_process(&tp, 51U);
    CHECK(side.frame_count == 1U);
    CHECK(last_event().kind == CAN_TP_EVENT_TX_DONE);
}

static void test_dead_driver_times_out(void)
{
    const uint8_t pdu[2] = {0x27, 0x01};

    setup();
    side.send_result = APP_ERR_STATE;
    CHECK(can_tp_send(&tp, pdu, sizeof(pdu), 0U) == APP_OK);
    can_tp_process(&tp, TIMEOUT);
    CHECK(last_event().kind == CAN_TP_EVENT_TX_ERROR);
    CHECK(last_event().error == CAN_TP_ERR_NOT_SENT);

    receive(s_lab_ff, 200U); /* Flow Control cannot be sent either. */
    can_tp_process(&tp, 200U + TIMEOUT);
    CHECK(last_event().kind == CAN_TP_EVENT_RX_ERROR);
    CHECK(last_event().error == CAN_TP_ERR_NOT_SENT);
}

static void test_dead_driver_during_segments(void)
{
    start_long_message();
    receive(s_lab_fc, 1U);
    side.send_result = APP_ERR_BUSY;
    can_tp_process(&tp, 1U);
    can_tp_process(&tp, 1U + TIMEOUT);
    CHECK(last_event().kind == CAN_TP_EVENT_TX_ERROR);
    CHECK(last_event().error == CAN_TP_ERR_NOT_SENT);
    CHECK(last_event().done == 6U);
}

static void test_link_failure_cancels_both_directions(void)
{
    start_long_message();
    receive(s_lab_ff, 0U);
    can_tp_link_failed(&tp);
    CHECK(event_back(1U).kind == CAN_TP_EVENT_RX_ERROR);
    CHECK(last_event().kind == CAN_TP_EVENT_TX_ERROR);
    CHECK(last_event().error == CAN_TP_ERR_LINK);
    can_tp_process(&tp, 10U * TIMEOUT);
    CHECK(side.frame_count == 1U);

    can_tp_link_failed(&tp); /* Idle: the owner still has to be told. */
    CHECK(last_event().kind == CAN_TP_EVENT_TX_ERROR);
}

static void test_both_directions_at_once(void)
{
    const uint8_t fc[8] = {0x30, 0, 0, 0x55, 0x55, 0x55, 0x55, 0x55};

    start_long_message();
    receive(s_lab_ff, 1U);
    receive(fc, 1U);
    for (uint32_t i = 0U; i < 8U; i++) {
        can_tp_process(&tp, 1U);
    }
    receive(s_lab_cf, 2U);
    CHECK(count_events(CAN_TP_EVENT_TX_DONE) == 1U);
    CHECK(count_events(CAN_TP_EVENT_RX_COMPLETE) == 1U);
    CHECK(side.frame_count == 6U); /* FF, 4 CF and one FC. */
}

static void test_bad_arguments(void)
{
    can_tp_config_t config = config_of(&side);

    CHECK(can_tp_init(NULL, &config) == APP_ERR_PARAM);
    CHECK(can_tp_init(&tp, NULL) == APP_ERR_PARAM);
    config.st_min_ms = 128U;
    CHECK(can_tp_init(&tp, &config) == APP_ERR_PARAM);
    config = config_of(&side);
    config.timeout_ms = 0U;
    CHECK(can_tp_init(&tp, &config) == APP_ERR_PARAM);
    config = config_of(&side);
    config.send = NULL;
    CHECK(can_tp_init(&tp, &config) == APP_ERR_PARAM);
    config = config_of(&side);
    config.notify = NULL;
    CHECK(can_tp_init(&tp, &config) == APP_ERR_PARAM);

    setup();
    can_tp_receive(NULL, s_lab_ff, 8U, 0U);
    can_tp_receive(&tp, NULL, 8U, 0U);
    can_tp_receive(&tp, s_lab_ff, 9U, 0U);
    can_tp_process(NULL, 0U);
    can_tp_link_failed(NULL);
    CHECK(count_events(CAN_TP_EVENT_RX_FIRST) == 0U);
}

static void test_every_error_has_a_text(void)
{
    for (uint32_t i = 0U; i <= (uint32_t)CAN_TP_ERR_UNEXPECTED; i++) {
        CHECK(strcmp(can_tp_error_text((can_tp_error_t)i), "?") != 0);
    }
    CHECK(strcmp(can_tp_error_text((can_tp_error_t)99), "?") == 0);
}

int main(void)
{
    test_lab_example_sender();
    test_lab_example_receiver();
    test_single_frame_is_padded();
    test_single_frame_reception_ignores_padding();
    test_short_dlc_is_accepted_only_if_the_payload_fits();
    test_malformed_frames_are_ignored();
    test_every_length_survives_the_round_trip();
    test_length_limits_of_send();
    test_wrong_sn_cancels_reception();
    test_missing_cf_times_out();
    test_timeout_across_tick_wrap();
    test_too_long_message_is_refused_with_overflow();
    test_short_last_segment_is_rejected();
    test_new_message_replaces_the_old_one();
    test_receiver_sends_fc_after_every_block();
    test_missing_fc_times_out();
    test_fc_other_than_continue_cancels();
    test_truncated_fc_is_ignored();
    test_fc_without_transmission_is_ignored();
    test_sender_respects_block_size_and_gap();
    test_st_min_encoding();
    test_st_min_zero_sends_without_gap();
    test_busy_driver_is_retried();
    test_dead_driver_times_out();
    test_dead_driver_during_segments();
    test_link_failure_cancels_both_directions();
    test_both_directions_at_once();
    test_bad_arguments();
    test_every_error_has_a_text();
    return check_report();
}
