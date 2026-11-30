/**
 * @file  test_app_can.c
 * @brief Host (PC) unit tests for app_timing and app_can with a fake can_port.
 *
 * This file is NOT part of the firmware build. Run from the project root:
 *
 *   gcc -std=c11 -Wall -Wextra -Werror -ICore/Inc Tests/test_app_can.c Core/Src/app_can.c Core/Src/app_timing.c Core/Src/can_trace.c Core/Src/can_frames.c Core/Src/crc8_j1850.c -o Tests/test_app_can.exe
 *   Tests/test_app_can.exe
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app_can.h"
#include "app_timing.h"
#include "can_frames.h"
#include "can_port.h"
#include "can_trace.h"
#include "dwt_clock.h"

#define CYCLES_PER_US (168U)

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

/* ---------- Fake can_port ---------- */

#define FAKE_DEPTH (64U)

static struct {
    can_frame_t rx[CAN_PORT_NODE_COUNT][FAKE_DEPTH];
    uint32_t rx_head[CAN_PORT_NODE_COUNT];
    uint32_t rx_tail[CAN_PORT_NODE_COUNT];
    can_frame_t sent[CAN_PORT_NODE_COUNT];
    uint32_t sent_count[CAN_PORT_NODE_COUNT];
    can_port_node_t last_order[2];
    uint32_t order_count;
    app_error_t send_result;
    can_port_stats_t stats;
    app_error_t stats_result;
    bool loop_back;
    bool drop_next_request;
    uint32_t cycles;
    can_frame_t extra[8];
    can_port_node_t extra_node[8];
    uint32_t extra_count;
    uint32_t extra_fail_at; /* 1-based call that fails, 0 = none. */
    bool rx_held;
    uint32_t hold_calls;
} fake;

uint32_t dwt_clock_cycles(void)
{
    return fake.cycles;
}

app_error_t can_port_send_extra(can_port_node_t node, const can_frame_t *frame)
{
    if ((fake.extra_count + 1U) == fake.extra_fail_at) {
        return APP_ERR_STATE;
    }
    fake.extra[fake.extra_count % 8U] = *frame;
    fake.extra_node[fake.extra_count % 8U] = node;
    fake.extra_count++;
    return APP_OK;
}

app_error_t can_port_hold_rx(can_port_node_t node, bool hold)
{
    CHECK(node == CAN_PORT_NODE1);
    fake.rx_held = hold;
    fake.hold_calls++;
    return APP_OK;
}

static void deliver(can_port_node_t node, const can_frame_t *frame)
{
    fake.rx[node][fake.rx_head[node] % FAKE_DEPTH] = *frame;
    fake.rx_head[node]++;
}

app_error_t can_port_send(can_port_node_t node, const can_frame_t *frame)
{
    if (fake.send_result != APP_OK) {
        return fake.send_result;
    }
    fake.sent[node] = *frame;
    fake.sent_count[node]++;
    if (fake.order_count < 2U) {
        fake.last_order[fake.order_count] = node;
    }
    fake.order_count++;

    if (fake.loop_back) {
        if ((node == CAN_PORT_NODE2) && fake.drop_next_request) {
            fake.drop_next_request = false;
        } else {
            deliver((node == CAN_PORT_NODE1) ? CAN_PORT_NODE2 : CAN_PORT_NODE1, frame);
        }
    }
    return APP_OK;
}

app_error_t can_port_receive(can_port_node_t node, can_frame_t *frame)
{
    if (fake.rx_tail[node] == fake.rx_head[node]) {
        return APP_ERR_EMPTY;
    }
    *frame = fake.rx[node][fake.rx_tail[node] % FAKE_DEPTH];
    fake.rx_tail[node]++;
    return APP_OK;
}

app_error_t can_port_get_stats(can_port_node_t node, can_port_stats_t *stats)
{
    CHECK(node == CAN_PORT_NODE1);
    *stats = fake.stats;
    return fake.stats_result;
}

/* ---------- Helpers ---------- */

static void setup(uint32_t now_ms)
{
    memset(&fake, 0, sizeof(fake));
    CHECK(app_can_init(now_ms, CYCLES_PER_US) == APP_OK);
}

static app_can_status_t status(void)
{
    app_can_status_t result;

    memset(&result, 0xFF, sizeof(result));
    CHECK(app_can_get_status(&result) == APP_OK);
    return result;
}

static void deliver_request(uint8_t value0, uint8_t value1, uint8_t counter)
{
    const can_request_t request = {.value0 = value0, .value1 = value1, .counter = counter};
    can_frame_t frame;

    CHECK(can_frames_pack_request(&request, &frame) == APP_OK);
    deliver(CAN_PORT_NODE1, &frame);
}

static void run(uint32_t from_ms, uint32_t to_ms)
{
    for (uint32_t t = from_ms; t != (to_ms + 1U); t++) {
        app_can_process(t);
    }
}

/* Report one finished CAN1 transmission at the given time. */
static void finish_tx(uint32_t time_us, uint32_t now_ms)
{
    fake.stats.tx_frames++;
    fake.stats.last_tx_cycles = time_us * CYCLES_PER_US;
    app_can_process(now_ms);
}

/* ---------- periodic ---------- */

static void test_periodic_fires_once_per_period(void)
{
    periodic_t p;
    uint32_t count = 0U;

    CHECK(periodic_init(&p, 20U, 100U) == APP_OK);
    CHECK(!periodic_is_due(&p, 100U));
    CHECK(!periodic_is_due(&p, 119U));
    CHECK(periodic_is_due(&p, 120U));
    CHECK(!periodic_is_due(&p, 120U));
    for (uint32_t t = 121U; t <= 1100U; t++) {
        count += periodic_is_due(&p, t) ? 1U : 0U;
    }
    CHECK(count == 49U);
    CHECK(p.skipped == 0U);
}

static void test_periodic_does_not_drift_when_polled_late(void)
{
    periodic_t p;

    CHECK(periodic_init(&p, 50U, 0U) == APP_OK);
    CHECK(periodic_is_due(&p, 53U)); /* 3 ms late... */
    CHECK(!periodic_is_due(&p, 99U));
    CHECK(periodic_is_due(&p, 100U)); /* ...but the next one is on the grid. */
}

static void test_periodic_counts_skipped_periods(void)
{
    periodic_t p;

    CHECK(periodic_init(&p, 20U, 0U) == APP_OK);
    CHECK(periodic_is_due(&p, 75U)); /* 20, 40 and 60 were due: one fires. */
    CHECK(p.skipped == 2U);
    CHECK(!periodic_is_due(&p, 79U));
    CHECK(periodic_is_due(&p, 80U));
}

static void test_periodic_survives_tick_wrap(void)
{
    periodic_t p;

    CHECK(periodic_init(&p, 20U, 0xFFFFFFF8U) == APP_OK);
    CHECK(!periodic_is_due(&p, 11U));
    CHECK(periodic_is_due(&p, 12U));
    CHECK(p.skipped == 0U);
}

static void test_periodic_rejects_bad_arguments(void)
{
    periodic_t p;

    CHECK(periodic_init(NULL, 20U, 0U) == APP_ERR_PARAM);
    CHECK(periodic_init(&p, 0U, 0U) == APP_ERR_PARAM);
    CHECK(!periodic_is_due(NULL, 0U));
}

/* ---------- jitter ---------- */

static void test_jitter_measures_early_and_late(void)
{
    jitter_t j;

    CHECK(jitter_init(&j, 50000U, CYCLES_PER_US) == APP_OK);
    CHECK(jitter_record(&j, 1000U) == APP_OK);
    CHECK(j.stats.samples == 0U);
    CHECK(jitter_record(&j, 1000U + (50120U * CYCLES_PER_US)) == APP_OK);
    CHECK(j.stats.last_us == 120);
    CHECK(jitter_record(&j, 1000U + (100000U * CYCLES_PER_US)) == APP_OK);
    CHECK(j.stats.last_us == -120);
    CHECK(j.stats.samples == 2U);
    CHECK((j.stats.min_us == -120) && (j.stats.max_us == 120));
    CHECK(j.stats.over_limit == 0U);
}

static void test_jitter_first_sample_sets_min_and_max(void)
{
    jitter_t j;

    CHECK(jitter_init(&j, 50000U, 1U) == APP_OK);
    CHECK(jitter_record(&j, 0U) == APP_OK);
    CHECK(jitter_record(&j, 50030U) == APP_OK);
    CHECK((j.stats.min_us == 30) && (j.stats.max_us == 30));
}

static void test_jitter_limit_is_inclusive_of_1_ms(void)
{
    jitter_t j;

    CHECK(jitter_init(&j, 50000U, 1U) == APP_OK);
    CHECK(jitter_record(&j, 0U) == APP_OK);
    CHECK(jitter_record(&j, 51000U) == APP_OK); /* +1000 us: still allowed. */
    CHECK(jitter_record(&j, 100000U) == APP_OK); /* -1000 us: still allowed. */
    CHECK(j.stats.over_limit == 0U);
    CHECK(jitter_record(&j, 151001U) == APP_OK); /* +1001 us. */
    CHECK(jitter_record(&j, 200000U) == APP_OK); /* -1001 us. */
    CHECK(j.stats.over_limit == 2U);
}

static void test_jitter_survives_counter_wrap_and_resync(void)
{
    jitter_t j;

    CHECK(jitter_init(&j, 50000U, 1U) == APP_OK);
    CHECK(jitter_record(&j, 0xFFFFFF00U) == APP_OK);
    CHECK(jitter_record(&j, 0xFFFFFF00U + 50005U) == APP_OK);
    CHECK(j.stats.last_us == 5);
    CHECK(jitter_resync(&j) == APP_OK);
    CHECK(jitter_record(&j, 12345U) == APP_OK);
    CHECK(j.stats.samples == 1U);
}

static void test_jitter_rejects_bad_arguments(void)
{
    jitter_t j;

    CHECK(jitter_init(NULL, 1U, 1U) == APP_ERR_PARAM);
    CHECK(jitter_init(&j, 0U, 1U) == APP_ERR_PARAM);
    CHECK(jitter_init(&j, 1U, 0U) == APP_ERR_PARAM);
    CHECK(jitter_record(NULL, 0U) == APP_ERR_PARAM);
    CHECK(jitter_resync(NULL) == APP_ERR_PARAM);
}

/* ---------- app_can: schedule ---------- */

static void test_request_is_sent_every_20_ms_with_counter(void)
{
    setup(1000U);
    run(1000U, 1019U);
    CHECK(fake.sent_count[CAN_PORT_NODE2] == 0U);
    for (uint32_t i = 0U; i < 40U; i++) { /* Crosses the 15 -> 0 wrap twice. */
        run(1020U + (20U * i), 1039U + (20U * i));
        CHECK(fake.sent_count[CAN_PORT_NODE2] == (i + 1U));
        CHECK(fake.sent[CAN_PORT_NODE2].id == 0x0A2U);
        CHECK(fake.sent[CAN_PORT_NODE2].data[0] == 0x12U);
        CHECK(fake.sent[CAN_PORT_NODE2].data[1] == 0x34U);
        CHECK(fake.sent[CAN_PORT_NODE2].data[6] == (i % 16U));
    }
}

static void test_no_response_before_the_first_request(void)
{
    setup(0U);
    run(0U, 500U);
    CHECK(fake.sent_count[CAN_PORT_NODE1] == 0U);
    CHECK(!status().has_request);
}

static void test_response_every_50_ms_uses_newest_request(void)
{
    setup(0U);
    deliver_request(0x01U, 0x02U, 0U);
    deliver_request(0xFFU, 0x02U, 1U);
    run(0U, 49U);
    CHECK(fake.sent_count[CAN_PORT_NODE1] == 0U);
    run(50U, 99U);
    CHECK(fake.sent_count[CAN_PORT_NODE1] == 1U);
    CHECK(fake.sent[CAN_PORT_NODE1].id == 0x012U);
    CHECK(fake.sent[CAN_PORT_NODE1].data[0] == 0xFFU);
    CHECK(fake.sent[CAN_PORT_NODE1].data[2] == 0x01U);
    CHECK(fake.sent[CAN_PORT_NODE1].data[7] == 0x19U);
    CHECK(status().response.data[7] == 0x19U);
    run(100U, 100U);
    CHECK(fake.sent_count[CAN_PORT_NODE1] == 2U);
}

static void test_response_is_requested_before_request_when_both_due(void)
{
    setup(0U);
    deliver_request(1U, 2U, 0U);
    run(0U, 99U);
    fake.order_count = 0U;
    app_can_process(100U);
    CHECK(fake.order_count == 2U);
    CHECK(fake.last_order[0] == CAN_PORT_NODE1);
    CHECK(fake.last_order[1] == CAN_PORT_NODE2);
}

static void test_set_values_changes_next_request(void)
{
    setup(0U);
    app_can_set_values(0x55U, 0x66U);
    run(0U, 20U);
    CHECK(fake.sent[CAN_PORT_NODE2].data[0] == 0x55U);
    CHECK(fake.sent[CAN_PORT_NODE2].data[1] == 0x66U);
}

static void test_counter_does_not_advance_when_send_fails(void)
{
    setup(0U);
    run(0U, 20U);
    CHECK(fake.sent[CAN_PORT_NODE2].data[6] == 0U);
    fake.send_result = APP_ERR_BUSY;
    run(21U, 60U);
    fake.send_result = APP_OK;
    run(61U, 80U);
    CHECK(fake.sent[CAN_PORT_NODE2].data[6] == 1U);
}

static void test_failed_response_is_not_reported_as_sent(void)
{
    setup(0U);
    deliver_request(1U, 2U, 0U);
    fake.send_result = APP_ERR_BUSY;
    run(0U, 60U);
    CHECK(status().response.id == 0U);
}

static void test_skipped_periods_are_reported(void)
{
    setup(0U);
    app_can_process(0U);
    app_can_process(110U); /* Loop stalled: 4 requests and 1 response lost. */
    CHECK(status().skipped_periods == 5U);
}

/* ---------- app_can: checking ---------- */

static void test_full_loop_runs_clean_for_10_seconds(void)
{
    app_can_status_t s;

    setup(0U);
    fake.loop_back = true;
    run(0U, 10005U);
    s = status();
    CHECK(fake.sent_count[CAN_PORT_NODE2] == 500U);
    CHECK(fake.sent_count[CAN_PORT_NODE1] == 200U);
    CHECK(s.requests_rx == 500U);
    CHECK(s.responses_rx == 200U);
    CHECK((s.counter_gaps == 0U) && (s.counter_repeats == 0U));
    CHECK((s.sum_errors == 0U) && (s.crc_errors == 0U) && (s.bad_frames == 0U));
    CHECK(s.has_request && s.has_response && s.check.app_ok);
    CHECK(!s.request_timeout && !s.response_timeout);
}

static void test_lost_request_is_seen_as_gap(void)
{
    setup(0U);
    fake.loop_back = true;
    run(0U, 45U);
    fake.drop_next_request = true;
    run(46U, 205U);
    CHECK(status().counter_gaps == 1U);
    CHECK(status().frames_missed == 1U);
    CHECK(status().counter.status == CAN_COUNTER_OK); /* Already recovered. */
}

static void test_repeat_and_large_gap(void)
{
    setup(0U);
    deliver_request(1U, 2U, 4U);
    deliver_request(1U, 2U, 4U);
    deliver_request(1U, 2U, 9U);
    app_can_process(1U);
    CHECK(status().counter_repeats == 1U);
    CHECK(status().counter_gaps == 1U);
    CHECK(status().frames_missed == 4U);
    CHECK(status().request.counter == 9U);
}

static void test_bad_response_is_counted_and_not_acknowledged(void)
{
    can_frame_t frame;

    setup(0U);
    CHECK(can_frames_pack_response(0x12U, 0x34U, &frame) == APP_OK);
    frame.data[7] ^= 0xFFU;
    deliver(CAN_PORT_NODE2, &frame);
    app_can_process(1U);
    CHECK(status().crc_errors == 1U);
    CHECK(status().sum_errors == 0U);
    CHECK(status().has_response && !status().check.app_ok);

    frame.data[2] = 0x47U; /* Sum and CRC both wrong now. */
    deliver(CAN_PORT_NODE2, &frame);
    app_can_process(2U);
    CHECK(status().crc_errors == 2U);
    CHECK(status().sum_errors == 1U);
}

static void test_bad_frames_are_ignored(void)
{
    const can_frame_t wrong_id = {.id = 0x123U, .dlc = 8U, .data = {0}};
    const can_frame_t wrong_dlc = {.id = 0x012U, .dlc = 2U, .data = {0}};

    setup(0U);
    deliver(CAN_PORT_NODE1, &wrong_id);
    deliver(CAN_PORT_NODE2, &wrong_dlc);
    app_can_process(1U);
    CHECK(status().bad_frames == 2U);
    CHECK(!status().has_request && !status().has_response);
    CHECK(status().requests_rx == 0U);
}

static void test_bad_response_frame_clears_old_verdict(void)
{
    const can_frame_t wrong_dlc = {.id = 0x012U, .dlc = 2U, .data = {0}};
    can_frame_t good;

    setup(0U);
    CHECK(can_frames_pack_response(1U, 2U, &good) == APP_OK);
    deliver(CAN_PORT_NODE2, &good);
    app_can_process(1U);
    CHECK(status().check.app_ok);
    deliver(CAN_PORT_NODE2, &wrong_dlc);
    app_can_process(2U);
    CHECK(!status().check.app_ok);
}

static void test_timeouts_set_and_clear(void)
{
    can_frame_t response;

    setup(0U);
    run(0U, 99U);
    CHECK(!status().request_timeout);
    app_can_process(100U);
    CHECK(status().request_timeout);
    CHECK(!status().response_timeout);
    app_can_process(250U);
    CHECK(status().response_timeout);

    deliver_request(1U, 2U, 0U);
    CHECK(can_frames_pack_response(1U, 2U, &response) == APP_OK);
    deliver(CAN_PORT_NODE2, &response);
    app_can_process(251U);
    CHECK(!status().request_timeout && !status().response_timeout);
}

static void test_responses_continue_with_last_data_after_timeout(void)
{
    setup(0U);
    deliver_request(1U, 2U, 0U);
    run(0U, 400U);
    CHECK(status().request_timeout);
    CHECK(fake.sent_count[CAN_PORT_NODE1] == 8U);
}

/* ---------- app_can: jitter ---------- */

static void test_jitter_comes_from_transmit_timestamps(void)
{
    setup(0U);
    finish_tx(50000U, 50U);
    CHECK(status().jitter.samples == 0U);
    finish_tx(100250U, 100U);
    CHECK(status().jitter.samples == 1U);
    CHECK(status().jitter.last_us == 250);
    app_can_process(101U); /* No new transmission: no new sample. */
    CHECK(status().jitter.samples == 1U);
}

static void test_jitter_resyncs_when_transmissions_were_missed(void)
{
    setup(0U);
    finish_tx(50000U, 50U);
    fake.stats.tx_frames++; /* Two completions between polls. */
    finish_tx(150000U, 150U);
    CHECK(status().jitter.samples == 0U);
    finish_tx(200000U, 200U);
    CHECK(status().jitter.samples == 1U);
    CHECK(status().jitter.last_us == 0);
}

static void test_jitter_ignores_long_pauses(void)
{
    setup(0U);
    finish_tx(50000U, 50U);
    finish_tx(2050000U, 2050U); /* Bus was unplugged: not a period sample. */
    CHECK(status().jitter.samples == 0U);
    finish_tx(2100000U, 2100U);
    CHECK(status().jitter.samples == 1U);
}

static void test_jitter_ignores_unavailable_stats(void)
{
    setup(0U);
    fake.stats_result = APP_ERR_PARAM;
    finish_tx(50000U, 50U);
    finish_tx(100000U, 100U);
    CHECK(status().jitter.samples == 0U);
}

static void test_init_resets_and_rejects_bad_arguments(void)
{
    setup(0U);
    deliver_request(1U, 2U, 0U);
    app_can_process(1U);
    CHECK(status().has_request);
    setup(0U);
    CHECK(!status().has_request);
    CHECK(status().requests_rx == 0U);
    CHECK(app_can_init(0U, 0U) == APP_ERR_PARAM);
    CHECK(app_can_get_status(NULL) == APP_ERR_PARAM);
}

static void test_init_ignores_transmissions_before_start(void)
{
    memset(&fake, 0, sizeof(fake));
    fake.stats.tx_frames = 7U;
    CHECK(app_can_init(0U, CYCLES_PER_US) == APP_OK);
    app_can_process(1U);
    finish_tx(50000U, 50U);
    finish_tx(100000U, 100U);
    CHECK(status().jitter.samples == 1U);
}

/* ---------- app_can: test modes ---------- */

static void test_counter_repeat_fault(void)
{
    setup(0U);
    fake.loop_back = true;
    run(0U, 105U);
    CHECK(app_can_inject_counter(APP_CAN_COUNTER_REPEAT, 0U) == APP_OK);
    run(106U, 305U);
    CHECK(status().counter_repeats == 1U);
    CHECK((status().counter_gaps == 0U) && (status().frames_missed == 0U));
}

static void test_counter_skip_fault(void)
{
    setup(0U);
    fake.loop_back = true;
    run(0U, 105U);
    CHECK(app_can_inject_counter(APP_CAN_COUNTER_SKIP, 3U) == APP_OK);
    run(106U, 305U);
    CHECK((status().counter_gaps == 1U) && (status().frames_missed == 3U));
    CHECK(status().counter_repeats == 0U);

    CHECK(app_can_inject_counter(APP_CAN_COUNTER_SKIP, 15U) == APP_OK);
    run(306U, 505U);
    CHECK(status().counter_repeats == 1U); /* Blind spot: looks like a repeat. */
    CHECK(status().counter_gaps == 1U);
}

static void test_counter_lose_fault(void)
{
    uint32_t sent;

    setup(0U);
    fake.loop_back = true;
    run(0U, 105U);
    sent = fake.sent_count[CAN_PORT_NODE2];
    CHECK(app_can_inject_counter(APP_CAN_COUNTER_LOSE, 4U) == APP_OK);
    run(106U, 185U);
    CHECK(fake.sent_count[CAN_PORT_NODE2] == sent); /* Really not sent. */
    run(186U, 305U);
    CHECK((status().counter_gaps == 1U) && (status().frames_missed == 4U));

    CHECK(app_can_inject_counter(APP_CAN_COUNTER_LOSE, 16U) == APP_OK);
    run(306U, 600U);
    CHECK(status().request_timeout); /* 16 lost: only the timeout reveals it... */
    run(601U, 800U);
    CHECK(status().counter_gaps == 1U); /* ...the counter does not. */
    CHECK(!status().request_timeout);
}

static void test_counter_fault_arguments(void)
{
    setup(0U);
    CHECK(app_can_inject_counter(APP_CAN_COUNTER_SKIP, 0U) == APP_ERR_PARAM);
    CHECK(app_can_inject_counter(APP_CAN_COUNTER_SKIP, 16U) == APP_ERR_PARAM);
    CHECK(app_can_inject_counter(APP_CAN_COUNTER_LOSE, 0U) == APP_ERR_PARAM);
    CHECK(app_can_inject_counter(APP_CAN_COUNTER_LOSE, 51U) == APP_ERR_PARAM);
}

/* Run until the arbitration frames have been requested; returns the time. */
static uint32_t start_arbitration(void)
{
    uint32_t t;

    setup(0U);
    deliver_request(0x12U, 0x34U, 0U);
    run(0U, 100U);
    app_can_start_arbitration();
    fake.cycles = 1000U;
    for (t = 101U; (t < 400U) && (fake.extra_count < 3U); t++) {
        app_can_process(t);
    }
    CHECK(fake.extra_count == 3U);
    return t - 1U;
}

/* Deliver the two competing frames, received at the given times. */
static void finish_arbitration(uint32_t response_us, uint32_t request_us, uint32_t now_ms)
{
    can_frame_t request = fake.extra[1];
    can_frame_t response = fake.extra[2];

    request.timestamp = 1000U + (request_us * CYCLES_PER_US);
    response.timestamp = 1000U + (response_us * CYCLES_PER_US);
    deliver(CAN_PORT_NODE1, &request);
    deliver(CAN_PORT_NODE2, &response);
    app_can_process(now_ms);
}

static void test_arbitration_request_order_and_quiet_time(void)
{
    const uint32_t t = start_arbitration();

    CHECK((fake.extra_node[0] == CAN_PORT_NODE1) && (fake.extra[0].id == 0x700U));
    CHECK((fake.extra_node[1] == CAN_PORT_NODE2) && (fake.extra[1].id == 0x0A2U));
    CHECK((fake.extra_node[2] == CAN_PORT_NODE1) && (fake.extra[2].id == 0x012U));
    CHECK(((t % 20U) >= 3U) && ((t % 20U) <= 14U)); /* Far from every 20 ms... */
    CHECK(((t % 50U) >= 3U) && ((t % 50U) <= 44U)); /* ...and 50 ms slot. */
    CHECK(status().arbitration.state == APP_CAN_ARB_RUNNING);
}

/* Whenever the command arrives, the test never runs close to a regular frame. */
static void test_arbitration_waits_for_quiet_time(void)
{
    for (uint32_t offset = 0U; offset < 100U; offset++) {
        uint32_t t;

        setup(0U);
        deliver_request(1U, 2U, 0U);
        run(0U, 200U + offset);
        app_can_start_arbitration();
        for (t = 201U + offset; (t < 600U) && (fake.extra_count == 0U); t++) {
            app_can_process(t);
        }
        t--;
        CHECK(fake.extra_count == 3U);
        CHECK(((t % 20U) >= 3U) && ((t % 20U) <= 14U));
        CHECK(((t % 50U) >= 3U) && ((t % 50U) <= 44U));
    }
}

static void test_arbitration_verdicts(void)
{
    uint32_t t = start_arbitration();

    finish_arbitration(480U, 720U, t + 1U);
    CHECK(status().arbitration.state == APP_CAN_ARB_PASS);
    CHECK((status().arbitration.response_us == 480U) && (status().arbitration.request_us == 720U));
    CHECK(status().arbitration.runs == 1U);

    t = start_arbitration();
    finish_arbitration(720U, 480U, t + 1U);
    CHECK(status().arbitration.state == APP_CAN_ARB_FAIL);

    t = start_arbitration();
    finish_arbitration(240U, 480U, t + 1U); /* Too early: no filler in front. */
    CHECK(status().arbitration.state == APP_CAN_ARB_UNCLEAR);

    t = start_arbitration();
    run(t + 1U, t + 10U); /* Frames never arrive. */
    CHECK(status().arbitration.state == APP_CAN_ARB_UNCLEAR);
}

static void test_arbitration_send_failure(void)
{
    setup(0U);
    deliver_request(1U, 2U, 0U);
    run(0U, 100U);
    fake.extra_fail_at = 2U;
    app_can_start_arbitration();
    run(101U, 200U);
    CHECK(status().arbitration.state == APP_CAN_ARB_UNCLEAR);
    CHECK(status().arbitration.runs == 1U);
}

static void test_arbitration_needs_a_request_first(void)
{
    setup(0U);
    app_can_start_arbitration();
    run(0U, 300U);
    CHECK(fake.extra_count == 0U);
    CHECK(status().arbitration.state == APP_CAN_ARB_PENDING);
}

static void test_arbitration_keeps_counter_and_jitter_clean(void)
{
    uint32_t t;

    setup(0U);
    fake.loop_back = true;
    run(0U, 100U);
    finish_tx(50000U, 101U);
    app_can_start_arbitration();
    for (t = 102U; (t < 400U) && (fake.extra_count < 3U); t++) {
        app_can_process(t);
    }
    t--;
    deliver(CAN_PORT_NODE1, &fake.extra[1]);
    finish_tx(70000U, t + 1U); /* Filler and test 0x012, off the grid. */
    finish_tx(70500U, t + 2U);
    run(t + 3U, 305U);
    CHECK(status().counter_gaps == 0U);
    CHECK(status().counter_repeats == 0U);
    CHECK(status().jitter.over_limit == 0U);
    CHECK(status().jitter.samples == 0U);
}

static void test_rx_hold_ends_by_itself(void)
{
    setup(0U);
    run(0U, 100U);
    app_can_hold_rx();
    CHECK(fake.rx_held && status().rx_hold);
    run(101U, 189U);
    CHECK(fake.rx_held);
    run(190U, 191U);
    CHECK(!fake.rx_held && !status().rx_hold);
    run(192U, 500U);
    CHECK(fake.hold_calls == 2U);
}

static void test_tx_timeout(void)
{
    setup(0U);
    finish_tx(1000U, 10U);
    run(11U, 259U);
    CHECK(!status().tx_timeout);
    run(260U, 261U);
    CHECK(status().tx_timeout);
    finish_tx(262000U, 262U);
    CHECK(!status().tx_timeout);
}

static void test_frames_are_handled_in_time_order(void)
{
    const can_request_t payload = {.value0 = 1U, .value1 = 2U, .counter = 0U};
    can_trace_entry_t e;
    can_frame_t request;
    can_frame_t response;

    setup(0U);
    CHECK(can_trace_init(CYCLES_PER_US) == APP_OK);
    can_trace_enable(true);
    CHECK(can_frames_pack_request(&payload, &request) == APP_OK);
    CHECK(can_frames_pack_response(1U, 2U, &response) == APP_OK);
    response.timestamp = 0xFFFFFF00U; /* Earlier, across the counter wrap. */
    request.timestamp = 0x00000100U;
    deliver(CAN_PORT_NODE1, &request);
    deliver(CAN_PORT_NODE2, &response);
    app_can_process(1U);
    CHECK((can_trace_peek(&e) == APP_OK) && (e.frame.id == 0x012U));
    can_trace_discard();
    CHECK((can_trace_peek(&e) == APP_OK) && (e.frame.id == 0x0A2U));
    CHECK(e.time_us == 3U); /* 0x200 cycles at 168 per us. */
    can_trace_enable(false);
}

static void test_periodic_remaining(void)
{
    periodic_t p;

    CHECK(periodic_init(&p, 20U, 100U) == APP_OK);
    CHECK(periodic_remaining(&p, 100U) == 20U);
    CHECK(periodic_remaining(&p, 119U) == 1U);
    CHECK(periodic_remaining(&p, 120U) == 0U);
    CHECK(periodic_remaining(&p, 500U) == 0U);
    CHECK(periodic_remaining(NULL, 0U) == 0U);
}

int main(void)
{
    test_counter_repeat_fault();
    test_counter_skip_fault();
    test_counter_lose_fault();
    test_counter_fault_arguments();
    test_arbitration_request_order_and_quiet_time();
    test_arbitration_waits_for_quiet_time();
    test_arbitration_verdicts();
    test_arbitration_send_failure();
    test_arbitration_needs_a_request_first();
    test_arbitration_keeps_counter_and_jitter_clean();
    test_rx_hold_ends_by_itself();
    test_tx_timeout();
    test_frames_are_handled_in_time_order();
    test_periodic_remaining();
    test_periodic_fires_once_per_period();
    test_periodic_does_not_drift_when_polled_late();
    test_periodic_counts_skipped_periods();
    test_periodic_survives_tick_wrap();
    test_periodic_rejects_bad_arguments();
    test_jitter_measures_early_and_late();
    test_jitter_first_sample_sets_min_and_max();
    test_jitter_limit_is_inclusive_of_1_ms();
    test_jitter_survives_counter_wrap_and_resync();
    test_jitter_rejects_bad_arguments();
    test_request_is_sent_every_20_ms_with_counter();
    test_no_response_before_the_first_request();
    test_response_every_50_ms_uses_newest_request();
    test_response_is_requested_before_request_when_both_due();
    test_set_values_changes_next_request();
    test_counter_does_not_advance_when_send_fails();
    test_failed_response_is_not_reported_as_sent();
    test_skipped_periods_are_reported();
    test_full_loop_runs_clean_for_10_seconds();
    test_lost_request_is_seen_as_gap();
    test_repeat_and_large_gap();
    test_bad_response_is_counted_and_not_acknowledged();
    test_bad_frames_are_ignored();
    test_bad_response_frame_clears_old_verdict();
    test_timeouts_set_and_clear();
    test_responses_continue_with_last_data_after_timeout();
    test_jitter_comes_from_transmit_timestamps();
    test_jitter_resyncs_when_transmissions_were_missed();
    test_jitter_ignores_long_pauses();
    test_jitter_ignores_unavailable_stats();
    test_init_resets_and_rejects_bad_arguments();
    test_init_ignores_transmissions_before_start();

    printf("%lu checks, %lu failures\n", (unsigned long)s_checks, (unsigned long)s_failures);
    return (s_failures == 0U) ? 0 : 1;
}
