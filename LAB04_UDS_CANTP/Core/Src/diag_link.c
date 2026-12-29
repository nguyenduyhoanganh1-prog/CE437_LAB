/**
 * @file  diag_link.c
 * @brief Connects both CAN controllers with one CanTp instance each.
 */
#include "diag_link.h"

#include <stdbool.h>
#include <string.h>

#include "diag_config.h"
#include "diag_log.h"
#include "frame_queue.h"

#define PCI_TYPE_MASK   (0xF0U)
#define PCI_CONSECUTIVE (0x20U)
#define PCI_LOW_MASK    (0x0FU)

typedef struct {
    uint32_t tx_id;
    uint32_t rx_id;
    const char *tx_tag;
    const char *rx_tag;
} link_config_t;

typedef struct {
    const link_config_t *config;
    can_port_node_t node;
    can_tp_t tp;
    diag_link_handler_t handler;
    diag_link_stats_t stats;
    bool tx_pending; /* A frame waits for its acknowledge on the bus. */
    bool tx_given_up; /* Already reported; only the withdrawal is still open. */
    uint32_t tx_since_ms;
    can_frame_t rx_frame; /* Frame being handled, for the log. */
} link_t;

static const link_config_t s_config[CAN_PORT_NODE_COUNT] = {
    [CAN_PORT_NODE1] = {DIAG_REQUEST_ID, DIAG_RESPONSE_ID, "CAN1-TX", "CAN1-RX"},
    [CAN_PORT_NODE2] = {DIAG_RESPONSE_ID, DIAG_REQUEST_ID, "CAN2-TX", "CAN2-RX"},
};

static link_t s_links[CAN_PORT_NODE_COUNT];
static diag_link_fault_t s_fault;
static diag_link_progress_t s_progress;
static uint32_t s_now_ms; /* Time of the current call, for the CanTp callbacks. */

/* ---------- CanTp callbacks ---------- */

static bool fault_applies(const link_t *link, const can_frame_t *frame)
{
    return (s_fault != DIAG_LINK_FAULT_NONE) && (link->node == CAN_PORT_NODE1) &&
           ((frame->data[0] & PCI_TYPE_MASK) == PCI_CONSECUTIVE);
}

static app_error_t send_frame(void *context, const uint8_t data[CAN_FRAME_DLC_MAX])
{
    link_t *link = context;
    char hex[DIAG_LOG_HEX_SIZE(CAN_FRAME_DLC_MAX)];
    can_frame_t frame = {.id = link->config->tx_id, .dlc = CAN_FRAME_DLC_MAX};
    app_error_t result;
    bool faulty;

    (void)memcpy(frame.data, data, sizeof(frame.data));
    faulty = fault_applies(link, &frame);
    if (faulty && (s_fault == DIAG_LINK_FAULT_DROP_CF)) {
        s_fault = DIAG_LINK_FAULT_NONE;
        diag_log("TEST", "CF sn=%u not sent on purpose",
                 (unsigned int)(frame.data[0] & PCI_LOW_MASK));
        return APP_OK;
    }
    if (faulty) {
        frame.data[0] = (uint8_t)(PCI_CONSECUTIVE | ((frame.data[0] + 1U) & PCI_LOW_MASK));
    }

    result = can_port_send(link->node, &frame);
    if (result != APP_OK) {
        return result; /* CanTp tries again and reports the timeout. */
    }
    if (faulty) {
        s_fault = DIAG_LINK_FAULT_NONE;
        diag_log("TEST", "CF sent with a wrong SN on purpose");
    }
    link->tx_pending = true;
    link->tx_given_up = false;
    link->tx_since_ms = s_now_ms;
    diag_log_detail(link->config->tx_tag, "id=%03lX dlc=%u data=%s", (unsigned long)frame.id,
                    (unsigned int)frame.dlc,
                    diag_log_hex(hex, sizeof(hex), frame.data, frame.dlc));
    return APP_OK;
}

static void reject_frame(link_t *link, const char *reason)
{
    const can_frame_t *frame = &link->rx_frame;
    char hex[DIAG_LOG_HEX_SIZE(CAN_FRAME_DLC_MAX)];

    link->stats.rejected++;
    diag_log(link->config->rx_tag, "REJECTED %s: id=%03lX dlc=%u data=%s", reason,
             (unsigned long)frame->id, (unsigned int)frame->dlc,
             diag_log_hex(hex, sizeof(hex), frame->data, frame->dlc));
}

static void log_received(const link_t *link, const can_tp_event_t *event)
{
    const char *tag = link->config->rx_tag;
    char hex[DIAG_LOG_HEX_SIZE(CAN_TP_PDU_MAX)];

    switch (event->kind) {
    case CAN_TP_EVENT_RX_SINGLE:
        diag_log_detail(tag, "SF len=%u pdu=%s", (unsigned int)event->length,
                        diag_log_hex(hex, sizeof(hex), event->pdu, event->length));
        break;
    case CAN_TP_EVENT_RX_FIRST:
        diag_log_detail(tag, "FF len=%u got=%u/%u", (unsigned int)event->length,
                        (unsigned int)event->done, (unsigned int)event->length);
        break;
    case CAN_TP_EVENT_RX_SEGMENT:
        diag_log_detail(tag, "CF sn=%u got=%u/%u", (unsigned int)event->sn,
                        (unsigned int)event->done, (unsigned int)event->length);
        break;
    case CAN_TP_EVENT_RX_COMPLETE:
        diag_log_detail(tag, "reassembled len=%u pdu=%s", (unsigned int)event->length,
                        diag_log_hex(hex, sizeof(hex), event->pdu, event->length));
        break;
    case CAN_TP_EVENT_FC_RECEIVED:
        diag_log_detail(tag, "FC fs=%u bs=%u stmin=0x%02X", (unsigned int)event->flow_status,
                        (unsigned int)event->block_size, (unsigned int)event->st_min);
        break;
    default:
        break; /* Sent frames are logged in send_frame(). */
    }
}

static void log_error(link_t *link, const can_tp_event_t *event)
{
    link->stats.tp_errors++;
    if (event->error == CAN_TP_ERR_LINK) {
        /* The byte counts would be misleading: "handed over" is not "received". */
        diag_log(link->config->tx_tag, "LINK ERROR, last frame not acknowledged");
    } else if (event->kind == CAN_TP_EVENT_TX_ERROR) {
        diag_log(link->config->tx_tag, "TP ERROR %s, sent=%u/%u", can_tp_error_text(event->error),
                 (unsigned int)event->done, (unsigned int)event->length);
    } else if (event->error == CAN_TP_ERR_WRONG_SN) {
        diag_log(link->config->rx_tag, "TP ERROR wrong SN=%u expected=%u, message discarded, got=%u/%u",
                 (unsigned int)event->sn, (unsigned int)event->expected_sn,
                 (unsigned int)event->done, (unsigned int)event->length);
    } else {
        diag_log(link->config->rx_tag, "TP ERROR %s, message discarded, got=%u/%u",
                 can_tp_error_text(event->error), (unsigned int)event->done,
                 (unsigned int)event->length);
    }
}

/* Follows long requests at the receiving end: bytes that the Tester handed to
 * its driver may still get lost. */
static void track_progress(const link_t *link, const can_tp_event_t *event)
{
    if (link->node == CAN_PORT_NODE2) {
        switch (event->kind) {
        case CAN_TP_EVENT_RX_FIRST:
        case CAN_TP_EVENT_RX_SEGMENT:
            s_progress = (diag_link_progress_t){DIAG_LINK_TP_RUNNING, event->done, event->length};
            break;
        case CAN_TP_EVENT_RX_COMPLETE:
            s_progress.state = DIAG_LINK_TP_DONE;
            break;
        case CAN_TP_EVENT_RX_ERROR:
            if (s_progress.state == DIAG_LINK_TP_RUNNING) {
                s_progress.state = DIAG_LINK_TP_FAILED;
            }
            break;
        default:
            break;
        }
    } else if ((event->kind == CAN_TP_EVENT_TX_ERROR) && (event->length > CAN_TP_SINGLE_MAX) &&
               (s_progress.state != DIAG_LINK_TP_RUNNING)) {
        /* Not even the First Frame arrived, or the ECU would be RUNNING. */
        s_progress = (diag_link_progress_t){DIAG_LINK_TP_FAILED, 0U, event->length};
    }
}

static void on_tp_event(void *context, const can_tp_event_t *event)
{
    link_t *link = context;

    if (event->kind == CAN_TP_EVENT_IGNORED) {
        reject_frame(link, can_tp_error_text(event->error));
    } else if ((event->kind == CAN_TP_EVENT_RX_ERROR) || (event->kind == CAN_TP_EVENT_TX_ERROR)) {
        log_error(link, event);
    } else {
        log_received(link, event);
    }
    track_progress(link, event);
    link->handler(event, s_now_ms);
}

/* ---------- Main loop ---------- */

/* A frame that nobody acknowledges stays in the mailbox and is repeated by the
 * hardware. Withdraw it, or an old request would reach the ECU much later. The
 * driver can refuse while a node is being restarted, so try until it is gone. */
static void supervise_tx(link_t *link, uint32_t now_ms)
{
    bool withdrawn;

    if (!link->tx_pending) {
        return;
    }
    if (can_port_tx_idle(link->node)) {
        link->tx_pending = false;
        return;
    }
    if ((uint32_t)(now_ms - link->tx_since_ms) < DIAG_TP_TIMEOUT_MS) {
        return;
    }

    withdrawn = (can_port_abort_tx(link->node) == APP_OK);
    link->tx_pending = !withdrawn;
    if (link->tx_given_up) {
        return;
    }
    link->tx_given_up = true;
    link->stats.link_errors++;
    if (!withdrawn) {
        diag_log(link->config->tx_tag, "could not withdraw the pending frame, trying again");
    }
    can_tp_link_failed(&link->tp);
}

static void receive_frame(link_t *link, uint32_t now_ms)
{
    const can_frame_t *frame = &link->rx_frame;

    /* The hardware filter already checks this; never rely on it alone. */
    if (frame->extended || frame->remote || (frame->id != link->config->rx_id)) {
        reject_frame(link, "wrong ID or frame type");
        return;
    }
    if (frame->dlc != CAN_FRAME_DLC_MAX) { /* Both sides pad every frame to 8 bytes. */
        reject_frame(link, "wrong DLC");
        return;
    }
    can_tp_receive(&link->tp, frame->data, frame->dlc, now_ms);
}

static void process_link(link_t *link, uint32_t now_ms)
{
    supervise_tx(link, now_ms);
    /* Bounded, so a flooded bus cannot keep the main loop here. */
    for (uint32_t i = 0U; i < FRAME_QUEUE_CAPACITY; i++) {
        if (can_port_receive(link->node, &link->rx_frame) != APP_OK) {
            break;
        }
        receive_frame(link, now_ms);
    }
    can_tp_process(&link->tp, now_ms);
}

app_error_t diag_link_init(diag_link_handler_t tester, diag_link_handler_t ecu)
{
    const diag_link_handler_t handlers[CAN_PORT_NODE_COUNT] = {tester, ecu};

    if ((tester == NULL) || (ecu == NULL)) {
        return APP_ERR_PARAM;
    }
    s_fault = DIAG_LINK_FAULT_NONE;
    s_progress = (diag_link_progress_t){0};

    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        link_t *link = &s_links[i];
        const can_tp_config_t config = {.send = send_frame,
                                        .notify = on_tp_event,
                                        .context = link,
                                        .block_size = DIAG_TP_BLOCK_SIZE,
                                        .st_min_ms = DIAG_TP_ST_MIN_MS,
                                        .timeout_ms = DIAG_TP_TIMEOUT_MS};

        *link = (link_t){.config = &s_config[i], .node = (can_port_node_t)i, .handler = handlers[i]};
        if (can_tp_init(&link->tp, &config) != APP_OK) {
            return APP_ERR_PARAM;
        }
    }
    return APP_OK;
}

app_error_t diag_link_send(can_port_node_t node, const uint8_t *pdu, size_t length,
                           uint32_t now_ms)
{
    if ((uint32_t)node >= (uint32_t)CAN_PORT_NODE_COUNT) {
        return APP_ERR_PARAM;
    }
    return can_tp_send(&s_links[node].tp, pdu, length, now_ms);
}

void diag_link_process(uint32_t now_ms)
{
    s_now_ms = now_ms;
    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        process_link(&s_links[i], now_ms);
    }
}

void diag_link_inject(diag_link_fault_t fault)
{
    s_fault = fault;
}

app_error_t diag_link_get_stats(can_port_node_t node, diag_link_stats_t *stats)
{
    if (((uint32_t)node >= (uint32_t)CAN_PORT_NODE_COUNT) || (stats == NULL)) {
        return APP_ERR_PARAM;
    }
    *stats = s_links[node].stats;
    return APP_OK;
}

diag_link_progress_t diag_link_get_progress(void)
{
    return s_progress;
}
