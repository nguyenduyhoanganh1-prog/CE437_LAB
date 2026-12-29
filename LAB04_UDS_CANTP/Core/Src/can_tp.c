/**
 * @file  can_tp.c
 * @brief CAN Transport Protocol (subset of ISO 15765-2).
 */
#include "can_tp.h"

#include <string.h>

/* Protocol Control Information: high nibble of byte 0 is the frame type. */
#define PCI_TYPE_SHIFT   (4U)
#define PCI_LOW_MASK     (0x0FU)
#define PCI_SINGLE       (0U)
#define PCI_FIRST        (1U)
#define PCI_CONSECUTIVE  (2U)
#define PCI_FLOW_CONTROL (3U)
#define BITS_PER_BYTE    (8U)

#define FF_PAYLOAD     (6U) /* 2 PCI bytes. */
#define CF_PAYLOAD_MAX (7U) /* 1 PCI byte. */
#define SF_PCI_SIZE    (1U)
#define FF_PCI_SIZE    (2U)
#define CF_PCI_SIZE    (1U)
#define FC_SIZE        (3U)
#define FIRST_SN       (1U) /* The First Frame counts as number 0. */

#define FC_CONTINUE (0U)
#define FC_WAIT     (1U)
#define FC_OVERFLOW (2U)

/* STmin byte: 0x00..0x7F are ms, 0xF1..0xF9 are 100..900 us, the rest is reserved. */
#define ST_MIN_MS_MAX   (0x7FU)
#define ST_MIN_US_FIRST (0xF1U)
#define ST_MIN_US_LAST  (0xF9U)

static uint8_t following_sn(uint8_t sn)
{
    return (uint8_t)((sn + 1U) & PCI_LOW_MASK);
}

static bool timed_out(const can_tp_t *tp, uint32_t since_ms, uint32_t now_ms)
{
    return (uint32_t)(now_ms - since_ms) >= tp->config.timeout_ms;
}

static void notify(const can_tp_t *tp, const can_tp_event_t *event)
{
    tp->config.notify(tp->config.context, event);
}

static app_error_t send_frame(const can_tp_t *tp, const uint8_t data[CAN_FRAME_DLC_MAX])
{
    return tp->config.send(tp->config.context, data);
}

/* ---------- Receiver ---------- */

static void ignore_frame(const can_tp_t *tp, can_tp_error_t error)
{
    const can_tp_event_t event = {.kind = CAN_TP_EVENT_IGNORED, .error = error};

    notify(tp, &event);
}

static void fail_rx(can_tp_t *tp, can_tp_error_t error, uint8_t sn)
{
    const can_tp_event_t event = {.kind = CAN_TP_EVENT_RX_ERROR,
                                  .error = error,
                                  .length = tp->rx.length,
                                  .done = tp->rx.done,
                                  .sn = sn,
                                  .expected_sn = tp->rx.next_sn};

    tp->rx.state = CAN_TP_RX_IDLE;
    notify(tp, &event);
}

/* A new message always wins over an unfinished one. */
static void drop_unfinished(can_tp_t *tp)
{
    if (tp->rx.state != CAN_TP_RX_IDLE) {
        fail_rx(tp, CAN_TP_ERR_INTERRUPTED, 0U);
    }
}

static void receive_single(can_tp_t *tp, const uint8_t *data, uint8_t dlc)
{
    const uint8_t length = data[0] & PCI_LOW_MASK;

    if ((length == 0U) || (length > CAN_TP_SINGLE_MAX) || (dlc < (length + SF_PCI_SIZE))) {
        ignore_frame(tp, CAN_TP_ERR_BAD_FRAME);
        return;
    }
    drop_unfinished(tp);
    (void)memcpy(tp->rx.pdu, &data[SF_PCI_SIZE], length);

    const can_tp_event_t event = {.kind = CAN_TP_EVENT_RX_SINGLE,
                                  .pdu = tp->rx.pdu,
                                  .length = length,
                                  .done = length};
    notify(tp, &event);
}

static void request_flow_control(can_tp_t *tp, uint8_t flow_status, uint32_t now_ms)
{
    tp->rx.flow_status = flow_status;
    tp->rx.since_ms = now_ms;
    tp->rx.state = CAN_TP_RX_SEND_FC;
}

static void receive_first(can_tp_t *tp, const uint8_t *data, uint8_t dlc, uint32_t now_ms)
{
    uint16_t length;

    if (dlc < CAN_FRAME_DLC_MAX) {
        ignore_frame(tp, CAN_TP_ERR_BAD_FRAME);
        return;
    }
    length = (uint16_t)(((uint16_t)(data[0] & PCI_LOW_MASK) << BITS_PER_BYTE) | data[1]);
    if (length <= CAN_TP_SINGLE_MAX) {
        ignore_frame(tp, CAN_TP_ERR_BAD_FRAME);
        return;
    }

    drop_unfinished(tp);
    tp->rx.length = length;
    tp->rx.done = 0U;
    tp->rx.next_sn = FIRST_SN;

    if (length > CAN_TP_PDU_MAX) {
        fail_rx(tp, CAN_TP_ERR_TOO_LONG, 0U);
        request_flow_control(tp, FC_OVERFLOW, now_ms); /* Tell the sender to stop. */
        return;
    }

    (void)memcpy(tp->rx.pdu, &data[FF_PCI_SIZE], FF_PAYLOAD);
    tp->rx.done = FF_PAYLOAD;
    request_flow_control(tp, FC_CONTINUE, now_ms);

    const can_tp_event_t event = {
        .kind = CAN_TP_EVENT_RX_FIRST, .length = length, .done = FF_PAYLOAD};
    notify(tp, &event);
}

/* Store the data of a checked segment and tell the owner. */
static void accept_segment(can_tp_t *tp, const uint8_t *data, uint16_t size, uint32_t now_ms)
{
    (void)memcpy(&tp->rx.pdu[tp->rx.done], &data[CF_PCI_SIZE], size);
    tp->rx.done = (uint16_t)(tp->rx.done + size);
    tp->rx.since_ms = now_ms;

    const can_tp_event_t segment = {.kind = CAN_TP_EVENT_RX_SEGMENT,
                                    .length = tp->rx.length,
                                    .done = tp->rx.done,
                                    .sn = tp->rx.next_sn,
                                    .expected_sn = tp->rx.next_sn};
    tp->rx.next_sn = following_sn(tp->rx.next_sn);
    notify(tp, &segment);
}

static void complete_reception(can_tp_t *tp)
{
    const can_tp_event_t event = {.kind = CAN_TP_EVENT_RX_COMPLETE,
                                  .pdu = tp->rx.pdu,
                                  .length = tp->rx.length,
                                  .done = tp->rx.done};

    tp->rx.state = CAN_TP_RX_IDLE;
    notify(tp, &event);
}

static void receive_consecutive(can_tp_t *tp, const uint8_t *data, uint8_t dlc, uint32_t now_ms)
{
    const uint8_t sn = data[0] & PCI_LOW_MASK;
    uint16_t size;

    if (tp->rx.state != CAN_TP_RX_WAIT_CF) {
        ignore_frame(tp, CAN_TP_ERR_UNEXPECTED);
        return;
    }
    if (sn != tp->rx.next_sn) {
        fail_rx(tp, CAN_TP_ERR_WRONG_SN, sn);
        return;
    }

    size = (uint16_t)(tp->rx.length - tp->rx.done); /* Bytes after that are padding. */
    if (size > CF_PAYLOAD_MAX) {
        size = CF_PAYLOAD_MAX;
    }
    if (dlc < (size + CF_PCI_SIZE)) {
        fail_rx(tp, CAN_TP_ERR_BAD_FRAME, sn);
        return;
    }

    accept_segment(tp, data, size, now_ms);
    if (tp->rx.done == tp->rx.length) {
        complete_reception(tp);
        return;
    }
    if (tp->config.block_size != 0U) {
        tp->rx.block_left--;
        if (tp->rx.block_left == 0U) {
            request_flow_control(tp, FC_CONTINUE, now_ms);
        }
    }
}

static void send_flow_control(can_tp_t *tp, uint32_t now_ms)
{
    uint8_t data[CAN_FRAME_DLC_MAX];

    (void)memset(data, CAN_TP_PADDING, sizeof(data));
    data[0] = (uint8_t)((PCI_FLOW_CONTROL << PCI_TYPE_SHIFT) | tp->rx.flow_status);
    data[1] = tp->config.block_size;
    data[2] = tp->config.st_min_ms;

    if (send_frame(tp, data) != APP_OK) {
        if (timed_out(tp, tp->rx.since_ms, now_ms)) {
            fail_rx(tp, CAN_TP_ERR_NOT_SENT, 0U);
        }
        return;
    }

    const can_tp_event_t event = {.kind = CAN_TP_EVENT_FC_SENT,
                                  .flow_status = tp->rx.flow_status,
                                  .block_size = data[1],
                                  .st_min = data[2]};
    tp->rx.block_left = tp->config.block_size;
    tp->rx.since_ms = now_ms;
    tp->rx.state = (tp->rx.flow_status == FC_CONTINUE) ? CAN_TP_RX_WAIT_CF : CAN_TP_RX_IDLE;
    notify(tp, &event);
}

static void process_rx(can_tp_t *tp, uint32_t now_ms)
{
    switch (tp->rx.state) {
    case CAN_TP_RX_SEND_FC:
        send_flow_control(tp, now_ms);
        break;
    case CAN_TP_RX_WAIT_CF:
        if (timed_out(tp, tp->rx.since_ms, now_ms)) {
            fail_rx(tp, CAN_TP_ERR_NO_CF, 0U);
        }
        break;
    case CAN_TP_RX_IDLE:
    default:
        break;
    }
}

/* ---------- Sender ---------- */

static void fail_tx(can_tp_t *tp, can_tp_error_t error)
{
    const can_tp_event_t event = {.kind = CAN_TP_EVENT_TX_ERROR,
                                  .error = error,
                                  .length = tp->tx.length,
                                  .done = tp->tx.done};

    tp->tx.state = CAN_TP_TX_IDLE;
    notify(tp, &event);
}

static void enter_tx(can_tp_t *tp, can_tp_tx_state_t state, uint32_t now_ms)
{
    tp->tx.state = state;
    tp->tx.since_ms = now_ms;
}

static void finish_tx(can_tp_t *tp)
{
    const can_tp_event_t event = {
        .kind = CAN_TP_EVENT_TX_DONE, .length = tp->tx.length, .done = tp->tx.done};

    tp->tx.state = CAN_TP_TX_IDLE;
    notify(tp, &event);
}

/* Returns false if the driver did not take the frame; gives up after the timeout. */
static bool try_send(can_tp_t *tp, const uint8_t data[CAN_FRAME_DLC_MAX], uint32_t now_ms)
{
    if (send_frame(tp, data) == APP_OK) {
        return true;
    }
    if (timed_out(tp, tp->tx.since_ms, now_ms)) {
        fail_tx(tp, CAN_TP_ERR_NOT_SENT);
    }
    return false;
}

static void send_first(can_tp_t *tp, uint32_t now_ms)
{
    const bool single = (tp->tx.length <= CAN_TP_SINGLE_MAX);
    const uint16_t size = single ? tp->tx.length : (uint16_t)FF_PAYLOAD;
    const size_t pci_size = single ? SF_PCI_SIZE : FF_PCI_SIZE;
    uint8_t data[CAN_FRAME_DLC_MAX];

    (void)memset(data, CAN_TP_PADDING, sizeof(data));
    if (single) {
        data[0] = (uint8_t)((PCI_SINGLE << PCI_TYPE_SHIFT) | tp->tx.length);
    } else {
        data[0] = (uint8_t)((PCI_FIRST << PCI_TYPE_SHIFT) | (tp->tx.length >> BITS_PER_BYTE));
        data[1] = (uint8_t)tp->tx.length;
    }
    (void)memcpy(&data[pci_size], tp->tx.pdu, size);

    if (!try_send(tp, data, now_ms)) {
        return;
    }
    tp->tx.done = size;
    if (single) {
        finish_tx(tp);
    } else {
        enter_tx(tp, CAN_TP_TX_WAIT_FC, now_ms);
    }
}

static void send_segment(can_tp_t *tp, uint32_t now_ms)
{
    uint16_t size = (uint16_t)(tp->tx.length - tp->tx.done);
    uint8_t data[CAN_FRAME_DLC_MAX];

    if (size > CF_PAYLOAD_MAX) {
        size = CF_PAYLOAD_MAX;
    }
    (void)memset(data, CAN_TP_PADDING, sizeof(data));
    data[0] = (uint8_t)((PCI_CONSECUTIVE << PCI_TYPE_SHIFT) | tp->tx.next_sn);
    (void)memcpy(&data[CF_PCI_SIZE], &tp->tx.pdu[tp->tx.done], size);

    if (!try_send(tp, data, now_ms)) {
        return;
    }
    tp->tx.done = (uint16_t)(tp->tx.done + size);
    tp->tx.next_sn = following_sn(tp->tx.next_sn);
    if (tp->tx.done == tp->tx.length) {
        finish_tx(tp);
        return;
    }
    if (tp->tx.block_size != 0U) {
        tp->tx.block_left--;
        if (tp->tx.block_left == 0U) {
            enter_tx(tp, CAN_TP_TX_WAIT_FC, now_ms);
            return;
        }
    }
    enter_tx(tp, CAN_TP_TX_GAP, now_ms);
}

static uint32_t decode_st_min(uint8_t raw)
{
    uint32_t ms = ST_MIN_MS_MAX; /* Reserved values mean the longest gap. */

    if (raw <= ST_MIN_MS_MAX) {
        ms = raw;
    } else if ((raw >= ST_MIN_US_FIRST) && (raw <= ST_MIN_US_LAST)) {
        ms = 1U; /* Less than one tick. */
    } else {
        /* Keep the maximum. */
    }
    return ms;
}

/* Waiting longer than asked for is allowed, waiting less is not. Two ticks that
 * differ by n can be as little as n-1 ms apart, so one more tick is needed. */
static bool gap_is_over(const can_tp_t *tp, uint32_t now_ms)
{
    return (tp->tx.st_min_ms == 0U) ||
           ((uint32_t)(now_ms - tp->tx.since_ms) > tp->tx.st_min_ms);
}

static void receive_flow_control(can_tp_t *tp, const uint8_t *data, uint8_t dlc, uint32_t now_ms)
{
    const uint8_t flow_status = data[0] & PCI_LOW_MASK;

    if (dlc < FC_SIZE) {
        ignore_frame(tp, CAN_TP_ERR_BAD_FRAME);
        return;
    }
    if (tp->tx.state != CAN_TP_TX_WAIT_FC) {
        ignore_frame(tp, CAN_TP_ERR_UNEXPECTED);
        return;
    }

    const can_tp_event_t event = {.kind = CAN_TP_EVENT_FC_RECEIVED,
                                  .flow_status = flow_status,
                                  .block_size = data[1],
                                  .st_min = data[2]};
    notify(tp, &event);

    switch (flow_status) {
    case FC_CONTINUE:
        tp->tx.block_size = data[1];
        tp->tx.block_left = data[1];
        tp->tx.st_min_ms = decode_st_min(data[2]);
        enter_tx(tp, CAN_TP_TX_SEGMENT, now_ms); /* STmin is for later segments only. */
        break;
    case FC_WAIT:
        fail_tx(tp, CAN_TP_ERR_FC_WAIT);
        break;
    case FC_OVERFLOW:
        fail_tx(tp, CAN_TP_ERR_FC_OVERFLOW);
        break;
    default:
        fail_tx(tp, CAN_TP_ERR_FC_INVALID);
        break;
    }
}

static void process_tx(can_tp_t *tp, uint32_t now_ms)
{
    switch (tp->tx.state) {
    case CAN_TP_TX_FIRST:
        send_first(tp, now_ms);
        break;
    case CAN_TP_TX_WAIT_FC:
        if (timed_out(tp, tp->tx.since_ms, now_ms)) {
            fail_tx(tp, CAN_TP_ERR_NO_FC);
        }
        break;
    case CAN_TP_TX_GAP:
        if (gap_is_over(tp, now_ms)) {
            enter_tx(tp, CAN_TP_TX_SEGMENT, now_ms);
            send_segment(tp, now_ms);
        }
        break;
    case CAN_TP_TX_SEGMENT:
        send_segment(tp, now_ms);
        break;
    case CAN_TP_TX_IDLE:
    default:
        break;
    }
}

/* ---------- Public functions ---------- */

app_error_t can_tp_init(can_tp_t *tp, const can_tp_config_t *config)
{
    if ((tp == NULL) || (config == NULL) || (config->send == NULL) || (config->notify == NULL) ||
        (config->timeout_ms == 0U) || (config->st_min_ms > ST_MIN_MS_MAX)) {
        return APP_ERR_PARAM;
    }

    (void)memset(tp, 0, sizeof(*tp));
    tp->config = *config;
    return APP_OK;
}

app_error_t can_tp_send(can_tp_t *tp, const uint8_t *pdu, size_t length, uint32_t now_ms)
{
    if ((tp == NULL) || (pdu == NULL) || (length == 0U) || (length > CAN_TP_PDU_MAX)) {
        return APP_ERR_PARAM;
    }
    if (tp->tx.state != CAN_TP_TX_IDLE) {
        return APP_ERR_BUSY;
    }

    (void)memcpy(tp->tx.pdu, pdu, length);
    tp->tx.length = (uint16_t)length;
    tp->tx.done = 0U;
    tp->tx.next_sn = FIRST_SN;
    enter_tx(tp, CAN_TP_TX_FIRST, now_ms);
    return APP_OK;
}

void can_tp_receive(can_tp_t *tp, const uint8_t *data, uint8_t dlc, uint32_t now_ms)
{
    if ((tp == NULL) || (data == NULL)) {
        return;
    }
    if ((dlc == 0U) || (dlc > CAN_FRAME_DLC_MAX)) {
        ignore_frame(tp, CAN_TP_ERR_BAD_FRAME);
        return;
    }

    switch (data[0] >> PCI_TYPE_SHIFT) {
    case PCI_SINGLE:
        receive_single(tp, data, dlc);
        break;
    case PCI_FIRST:
        receive_first(tp, data, dlc, now_ms);
        break;
    case PCI_CONSECUTIVE:
        receive_consecutive(tp, data, dlc, now_ms);
        break;
    case PCI_FLOW_CONTROL:
        receive_flow_control(tp, data, dlc, now_ms);
        break;
    default:
        ignore_frame(tp, CAN_TP_ERR_BAD_FRAME);
        break;
    }
}

void can_tp_process(can_tp_t *tp, uint32_t now_ms)
{
    if (tp == NULL) {
        return;
    }
    process_rx(tp, now_ms);
    process_tx(tp, now_ms);
}

void can_tp_link_failed(can_tp_t *tp)
{
    if (tp == NULL) {
        return;
    }
    if (tp->rx.state != CAN_TP_RX_IDLE) {
        fail_rx(tp, CAN_TP_ERR_LINK, 0U);
    }
    fail_tx(tp, CAN_TP_ERR_LINK);
}

const char *can_tp_error_text(can_tp_error_t error)
{
    static const char *const texts[] = {
        [CAN_TP_ERR_NONE] = "none",
        [CAN_TP_ERR_NOT_SENT] = "frame not accepted by CAN driver",
        [CAN_TP_ERR_LINK] = "CAN link, no ACK",
        [CAN_TP_ERR_NO_FC] = "timeout waiting for FC",
        [CAN_TP_ERR_NO_CF] = "timeout waiting for CF",
        [CAN_TP_ERR_WRONG_SN] = "wrong SN",
        [CAN_TP_ERR_FC_WAIT] = "FC wait not supported",
        [CAN_TP_ERR_FC_OVERFLOW] = "receiver buffer too small",
        [CAN_TP_ERR_FC_INVALID] = "invalid FC status",
        [CAN_TP_ERR_TOO_LONG] = "message too long",
        [CAN_TP_ERR_INTERRUPTED] = "interrupted by a new message",
        [CAN_TP_ERR_BAD_FRAME] = "malformed frame",
        [CAN_TP_ERR_UNEXPECTED] = "unexpected frame",
    };

    return ((uint32_t)error < (sizeof(texts) / sizeof(texts[0]))) ? texts[error] : "?";
}
