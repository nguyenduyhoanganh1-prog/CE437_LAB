/**
 * @file  app_can.c
 * @brief Application logic of both CAN nodes. Hardware independent (no HAL).
 */
#include "app_can.h"

#include <stddef.h>

#include "can_port.h"
#include "can_trace.h"
#include "dwt_clock.h"
#include "frame_queue.h"

#define US_PER_MS          (1000U)
#define RESPONSE_PERIOD_US (CAN_FRAMES_RESPONSE_PERIOD_MS * US_PER_MS)
#define JITTER_MAX_GAP_MS  (1000U) /* Longer pauses are outages, not jitter. */
#define MAX_FRAMES_PER_RUN (2U * FRAME_QUEUE_CAPACITY)

/* Arbitration test: a low-priority frame keeps the bus busy while 0x0A2 and
 * then 0x012 are requested, so both start arbitration together. */
#define ARB_FILLER_ID    (0x700U) /* Accepted by no filter. */
#define ARB_FILLER_BYTE  (0x55U)  /* Alternating bits, no stuffing in the data. */
#define ARB_WINDOW_MS    (5U)     /* All three frames fit easily. */
#define ARB_QUIET_MS     (6U)     /* No regular frame may be due this soon. */
#define ARB_SETTLE_MS    (3U)     /* The last regular frames must have ended. */
/* Two 8-byte frames last at least 2 x 216 us at 500 kbit/s: an earlier 0x012
 * means that the filler did not hold the bus. */
#define ARB_MIN_FIRST_US (400U)

typedef struct {
    uint32_t start_cycles;
    uint32_t start_ms;
    bool window; /* Frames and transmissions of the test may still show up. */
    bool has_response;
    bool has_request;
} arbitration_t;

typedef struct {
    periodic_t request_timer;
    periodic_t response_timer;
    can_request_t next_request; /* What CAN2 sends next. */
    can_counter_tracker_t tracker;
    can_frame_t slot[CAN_PORT_NODE_COUNT]; /* Oldest received frame of each node. */
    bool has_slot[CAN_PORT_NODE_COUNT];
    arbitration_t arb;
    uint32_t now_ms; /* Time of the current or last processing step. */
    uint32_t hold_start_ms;
    uint8_t lose_left; /* Requests still to be dropped on purpose. */
    uint32_t cycles_per_us;
    jitter_t jitter;
    uint32_t seen_tx_frames;
    uint32_t last_tx_ms;
    uint32_t last_request_ms;
    uint32_t last_response_ms;
    app_can_status_t status;
} app_can_t;

static app_can_t s_app;

app_error_t app_can_init(uint32_t now_ms, uint32_t cycles_per_us)
{
    can_port_stats_t stats;

    if (cycles_per_us == 0U) {
        return APP_ERR_PARAM;
    }

    s_app = (app_can_t){
        .next_request = {.value0 = APP_CAN_DEFAULT_VALUE0, .value1 = APP_CAN_DEFAULT_VALUE1},
        .cycles_per_us = cycles_per_us,
        .last_tx_ms = now_ms,
        .last_request_ms = now_ms,
        .last_response_ms = now_ms,
    };

    if ((periodic_init(&s_app.request_timer, CAN_FRAMES_REQUEST_PERIOD_MS, now_ms) != APP_OK) ||
        (periodic_init(&s_app.response_timer, CAN_FRAMES_RESPONSE_PERIOD_MS, now_ms) != APP_OK) ||
        (jitter_init(&s_app.jitter, RESPONSE_PERIOD_US, cycles_per_us) != APP_OK)) {
        return APP_ERR_PARAM;
    }

    /* Transmissions before this point do not belong to the schedule. */
    if (can_port_get_stats(CAN_PORT_NODE1, &stats) == APP_OK) {
        s_app.seen_tx_frames = stats.tx_frames;
    }
    return APP_OK;
}

static void count_counter_result(const can_counter_result_t *result)
{
    if (result->status == CAN_COUNTER_GAP) {
        s_app.status.counter_gaps++;
        s_app.status.frames_missed += result->missed;
    } else if (result->status == CAN_COUNTER_REPEAT) {
        s_app.status.counter_repeats++;
    } else {
        /* FIRST and OK need no bookkeeping. */
    }
}

static void advance_counter(uint8_t steps)
{
    s_app.next_request.counter =
        (uint8_t)((s_app.next_request.counter + steps) & CAN_FRAMES_COUNTER_MASK);
}

/* ---------- Arbitration test ---------- */

static void finish_arbitration(app_can_arb_state_t state)
{
    s_app.status.arbitration.state = state;
    s_app.status.arbitration.runs++;
}

static uint32_t arbitration_time_us(const can_frame_t *frame)
{
    return (uint32_t)(frame->timestamp - s_app.arb.start_cycles) / s_app.cycles_per_us;
}

static void judge_arbitration(void)
{
    const app_can_arb_t *arb = &s_app.status.arbitration;

    if (!s_app.arb.has_request || !s_app.arb.has_response) {
        return;
    }
    if ((arb->response_us < ARB_MIN_FIRST_US) || (arb->request_us < ARB_MIN_FIRST_US)) {
        finish_arbitration(APP_CAN_ARB_UNCLEAR);
    } else if (arb->response_us < arb->request_us) {
        finish_arbitration(APP_CAN_ARB_PASS);
    } else {
        finish_arbitration(APP_CAN_ARB_FAIL);
    }
}

static void note_arbitration_request(const can_frame_t *frame)
{
    if ((s_app.status.arbitration.state == APP_CAN_ARB_RUNNING) && !s_app.arb.has_request) {
        s_app.arb.has_request = true;
        s_app.status.arbitration.request_us = arbitration_time_us(frame);
        judge_arbitration();
    }
}

static void note_arbitration_response(const can_frame_t *frame)
{
    if ((s_app.status.arbitration.state == APP_CAN_ARB_RUNNING) && !s_app.arb.has_response) {
        s_app.arb.has_response = true;
        s_app.status.arbitration.response_us = arbitration_time_us(frame);
        judge_arbitration();
    }
}

static bool schedule_is_quiet(uint32_t now_ms)
{
    const uint32_t request_in = periodic_remaining(&s_app.request_timer, now_ms);
    const uint32_t response_in = periodic_remaining(&s_app.response_timer, now_ms);

    return (request_in >= ARB_QUIET_MS) && (response_in >= ARB_QUIET_MS) &&
           (request_in <= (CAN_FRAMES_REQUEST_PERIOD_MS - ARB_SETTLE_MS)) &&
           (response_in <= (CAN_FRAMES_RESPONSE_PERIOD_MS - ARB_SETTLE_MS));
}

static void run_arbitration(uint32_t now_ms)
{
    can_frame_t filler = {.id = ARB_FILLER_ID, .dlc = CAN_FRAMES_DLC};
    can_frame_t request;
    can_frame_t response;

    for (uint32_t i = 0U; i < CAN_FRAMES_DLC; i++) {
        filler.data[i] = ARB_FILLER_BYTE;
    }
    s_app.arb = (arbitration_t){.start_ms = now_ms, .window = true};
    s_app.status.arbitration.response_us = 0U;
    s_app.status.arbitration.request_us = 0U;
    s_app.status.arbitration.state = APP_CAN_ARB_RUNNING;

    if ((can_frames_pack_request(&s_app.next_request, &request) != APP_OK) ||
        (can_frames_pack_response(s_app.status.request.value0, s_app.status.request.value1,
                                  &response) != APP_OK)) {
        finish_arbitration(APP_CAN_ARB_UNCLEAR);
        return;
    }

    /* 0x0A2 is requested before 0x012, so request order cannot explain a PASS. */
    s_app.arb.start_cycles = dwt_clock_cycles();
    if (can_port_send_extra(CAN_PORT_NODE1, &filler) != APP_OK) {
        finish_arbitration(APP_CAN_ARB_UNCLEAR);
        return;
    }
    if (can_port_send_extra(CAN_PORT_NODE2, &request) != APP_OK) {
        finish_arbitration(APP_CAN_ARB_UNCLEAR);
        return;
    }
    advance_counter(1U);
    if (can_port_send_extra(CAN_PORT_NODE1, &response) != APP_OK) {
        finish_arbitration(APP_CAN_ARB_UNCLEAR);
    }
}

static void update_arbitration(uint32_t now_ms)
{
    if (s_app.arb.window && ((uint32_t)(now_ms - s_app.arb.start_ms) > ARB_WINDOW_MS)) {
        s_app.arb.window = false;
        if (s_app.status.arbitration.state == APP_CAN_ARB_RUNNING) {
            finish_arbitration(APP_CAN_ARB_UNCLEAR); /* A frame never arrived. */
        }
    }
    if ((s_app.status.arbitration.state == APP_CAN_ARB_PENDING) && s_app.status.has_request &&
        !s_app.status.rx_hold && schedule_is_quiet(now_ms)) {
        run_arbitration(now_ms);
    }
}

/* ---------- Reception ---------- */

/* CAN1 side: one received 0x0A2. */
static void handle_request(const can_frame_t *frame, uint32_t now_ms)
{
    can_request_t request;
    can_counter_result_t result;

    if (can_frames_unpack_request(frame, &request) != APP_OK) {
        s_app.status.bad_frames++;
        return;
    }
    if (can_frames_track_counter(&s_app.tracker, request.counter, &result) == APP_OK) {
        s_app.status.counter = result;
        count_counter_result(&result);
    }

    s_app.status.request = request;
    s_app.status.has_request = true;
    s_app.status.requests_rx++;
    s_app.last_request_ms = now_ms;
    note_arbitration_request(frame);
}

/* CAN2 side: one received 0x012. */
static void handle_response(const can_frame_t *frame, uint32_t now_ms)
{
    /* On error the verdict is cleared, so an old OK never survives. */
    if (can_frames_verify_response(frame, &s_app.status.check) != APP_OK) {
        s_app.status.bad_frames++;
        return;
    }

    s_app.status.sum_errors += s_app.status.check.sum_ok ? 0U : 1U;
    s_app.status.crc_errors += s_app.status.check.crc_ok ? 0U : 1U;
    s_app.status.has_response = true;
    s_app.status.responses_rx++;
    s_app.last_response_ms = now_ms;
    note_arbitration_response(frame);
}

static void fill_slots(void)
{
    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        if (!s_app.has_slot[i]) {
            s_app.has_slot[i] =
                (can_port_receive((can_port_node_t)i, &s_app.slot[i]) == APP_OK);
        }
    }
}

/* Node holding the older frame. At least one slot must be filled. */
static can_port_node_t older_slot(void)
{
    if (!s_app.has_slot[CAN_PORT_NODE2]) {
        return CAN_PORT_NODE1;
    }
    if (!s_app.has_slot[CAN_PORT_NODE1]) {
        return CAN_PORT_NODE2;
    }
    return ((int32_t)(s_app.slot[CAN_PORT_NODE1].timestamp -
                      s_app.slot[CAN_PORT_NODE2].timestamp) <= 0)
               ? CAN_PORT_NODE1
               : CAN_PORT_NODE2;
}

/* Handle received frames of both nodes in time order. The number per call is
 * bounded, so the schedule is never starved. */
static void drain_queues(uint32_t now_ms)
{
    for (uint32_t i = 0U; i < MAX_FRAMES_PER_RUN; i++) {
        can_port_node_t node;

        fill_slots();
        if (!s_app.has_slot[CAN_PORT_NODE1] && !s_app.has_slot[CAN_PORT_NODE2]) {
            return;
        }

        node = older_slot();
        can_trace_record(node, &s_app.slot[node]);
        if (node == CAN_PORT_NODE1) {
            handle_request(&s_app.slot[node], now_ms);
        } else {
            handle_response(&s_app.slot[node], now_ms);
        }
        s_app.has_slot[node] = false;
    }
}

/* Measure the real 0x012 period from the end-of-transmission timestamps. */
static void update_jitter(uint32_t now_ms)
{
    can_port_stats_t stats;
    uint32_t finished;

    if (can_port_get_stats(CAN_PORT_NODE1, &stats) != APP_OK) {
        return;
    }

    finished = stats.tx_frames - s_app.seen_tx_frames;
    if (finished == 0U) {
        return;
    }
    if (s_app.arb.window) { /* Test frames are not part of the schedule. */
        (void)jitter_resync(&s_app.jitter);
        s_app.seen_tx_frames = stats.tx_frames;
        s_app.last_tx_ms = now_ms;
        return;
    }
    if ((finished > 1U) ||((uint32_t)(now_ms - s_app.last_tx_ms) > JITTER_MAX_GAP_MS)) {
        (void)jitter_resync(&s_app.jitter); /* Cannot fail: pointer is valid. */
    }
    (void)jitter_record(&s_app.jitter, stats.last_tx_cycles);

    s_app.seen_tx_frames = stats.tx_frames;
    s_app.last_tx_ms = now_ms;
}

static void send_response(void)
{
    can_frame_t frame;

    if (!s_app.status.has_request) {
        return; /* Nothing to answer yet. */
    }
    if (can_frames_pack_response(s_app.status.request.value0, s_app.status.request.value1,
                                 &frame) != APP_OK) {
        return;
    }
    if (s_app.status.crc_fault) {
        (void)can_frames_corrupt_crc(&frame); /* Cannot fail: pointer is valid. */
    }
    /* A refused frame is counted by can_port; the next period tries again. */
    if (can_port_send(CAN_PORT_NODE1, &frame) == APP_OK) {
        s_app.status.response = frame;
    }
}

static void send_request(void)
{
    can_frame_t frame;

    if (s_app.lose_left > 0U) { /* Test mode: the frame is lost on purpose. */
        s_app.lose_left--;
        advance_counter(1U);
        return;
    }
    if (can_frames_pack_request(&s_app.next_request, &frame) != APP_OK) {
        return;
    }
    /* Advance only for frames really queued, so a retry is not seen as a gap. */
    if (can_port_send(CAN_PORT_NODE2, &frame) == APP_OK) {
        advance_counter(1U);
    }
}

static void update_rx_hold(uint32_t now_ms)
{
    if (s_app.status.rx_hold &&
        ((uint32_t)(now_ms - s_app.hold_start_ms) >= APP_CAN_RX_HOLD_MS)) {
        s_app.status.rx_hold = false;
        (void)can_port_hold_rx(CAN_PORT_NODE1, false); /* Constant, valid node. */
    }
}

void app_can_process(uint32_t now_ms)
{
    bool response_due;
    bool request_due;

    s_app.now_ms = now_ms;
    update_rx_hold(now_ms);
    drain_queues(now_ms);
    update_arbitration(now_ms);
    update_jitter(now_ms);

    response_due = periodic_is_due(&s_app.response_timer, now_ms);
    request_due = periodic_is_due(&s_app.request_timer, now_ms);

    /* Every 100 ms both are due. The response goes first so that its period,
     * which must stay within +/-1 ms, does not wait for the other frame. */
    if (response_due) {
        send_response();
    }
    if (request_due) {
        send_request();
    }

    s_app.status.request_timeout =
        ((uint32_t)(now_ms - s_app.last_request_ms) >= APP_CAN_REQUEST_TIMEOUT_MS);
    s_app.status.response_timeout =
        ((uint32_t)(now_ms - s_app.last_response_ms) >= APP_CAN_RESPONSE_TIMEOUT_MS);
    s_app.status.tx_timeout =
        ((uint32_t)(now_ms - s_app.last_tx_ms) >= APP_CAN_RESPONSE_TIMEOUT_MS);
}

app_error_t app_can_inject_counter(app_can_counter_fault_t fault, uint8_t n)
{
    app_error_t result = APP_OK;

    if (fault == APP_CAN_COUNTER_REPEAT) {
        advance_counter(CAN_FRAMES_COUNTER_MASK); /* Minus one, modulo 16. */
    } else if ((fault == APP_CAN_COUNTER_SKIP) && (n >= 1U) && (n <= APP_CAN_SKIP_MAX)) {
        advance_counter(n);
    } else if ((fault == APP_CAN_COUNTER_LOSE) && (n >= 1U) && (n <= APP_CAN_LOSE_MAX)) {
        s_app.lose_left = n;
    } else {
        result = APP_ERR_PARAM;
    }
    return result;
}

void app_can_start_arbitration(void)
{
    if (s_app.status.arbitration.state != APP_CAN_ARB_RUNNING) {
        s_app.status.arbitration.state = APP_CAN_ARB_PENDING;
    }
}

void app_can_hold_rx(void)
{
    if (can_port_hold_rx(CAN_PORT_NODE1, true) == APP_OK) {
        s_app.status.rx_hold = true;
        s_app.hold_start_ms = s_app.now_ms;
    }
}

void app_can_set_values(uint8_t value0, uint8_t value1)
{
    s_app.next_request.value0 = value0;
    s_app.next_request.value1 = value1;
}

void app_can_set_crc_fault(bool enable)
{
    s_app.status.crc_fault = enable;
}

app_error_t app_can_get_status(app_can_status_t *status)
{
    if (status == NULL) {
        return APP_ERR_PARAM;
    }

    *status = s_app.status;
    status->jitter = s_app.jitter.stats;
    status->skipped_periods = s_app.request_timer.skipped + s_app.response_timer.skipped;
    return APP_OK;
}
