/**
 * @file  can_port.c
 * @brief CAN hardware layer for CAN1 and CAN2.
 */
#include "can_port.h"

#include <stddef.h>

#include "can.h"
#include "dwt_clock.h"
#include "frame_queue.h"

/* CAN1 owns filter banks 0..13, CAN2 owns banks 14..27. */
#define CAN1_FILTER_BANK       (0U)
#define CAN2_FILTER_BANK       (14U)
#define CAN2_FIRST_FILTER_BANK (14U)
#define STD_ID_FILTER_SHIFT    (5U) /* STDID[10:0] sits in bits 15..5 of the high half-word. */
#define STD_ID_MAX             (0x7FFU)
#define TX_MAILBOX_COUNT       (3U)

#define NODE_INTERRUPTS                                                                \
    (CAN_IT_TX_MAILBOX_EMPTY | CAN_IT_RX_FIFO0_MSG_PENDING | CAN_IT_RX_FIFO0_OVERRUN | \
     CAN_IT_ERROR_WARNING | CAN_IT_ERROR_PASSIVE | CAN_IT_BUSOFF |                     \
     CAN_IT_LAST_ERROR_CODE | CAN_IT_ERROR)

#define PROTOCOL_ERRORS                                                     \
    (HAL_CAN_ERROR_STF | HAL_CAN_ERROR_FOR | HAL_CAN_ERROR_ACK |            \
     HAL_CAN_ERROR_BR | HAL_CAN_ERROR_BD | HAL_CAN_ERROR_CRC)

/* Errors a node meets while transmitting. The HAL never reports TERR while
 * automatic retransmission is on, so ACK and bit errors are what counts here.
 * Losing arbitration (ALST) is normal bus behaviour, not an error. */
#define TX_ERRORS                                                           \
    (HAL_CAN_ERROR_ACK | HAL_CAN_ERROR_BR | HAL_CAN_ERROR_BD |              \
     HAL_CAN_ERROR_TX_TERR0 | HAL_CAN_ERROR_TX_TERR1 | HAL_CAN_ERROR_TX_TERR2)

/* See can_port.h: one preemption priority for every CAN interrupt. */
#define CAN_IRQ_PRIORITY (1U)

typedef struct {
    CAN_HandleTypeDef *hcan;
    uint16_t rx_id;
    uint32_t filter_bank;
} node_config_t;

typedef struct {
    frame_queue_t rx_queue;
    volatile can_port_stats_t stats; /* Event counters, shared with the ISR. */
    volatile bool bus_off_seen;      /* Current bus-off has already been counted. */
    bool rx_hold;                    /* Test mode, main loop only. */
} node_state_t;

static const node_config_t s_config[CAN_PORT_NODE_COUNT] = {
    [CAN_PORT_NODE1] = {&hcan1, CAN_FRAMES_REQUEST_ID, CAN1_FILTER_BANK},
    [CAN_PORT_NODE2] = {&hcan2, CAN_FRAMES_RESPONSE_ID, CAN2_FILTER_BANK},
};

static node_state_t s_state[CAN_PORT_NODE_COUNT];

static bool is_valid_node(can_port_node_t node)
{
    return ((uint32_t)node < (uint32_t)CAN_PORT_NODE_COUNT);
}

/* Map a HAL handle to its node state, or NULL if it is not ours. */
static node_state_t *find_state(const CAN_HandleTypeDef *hcan)
{
    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        if (s_config[i].hcan == hcan) {
            return &s_state[i];
        }
    }
    return NULL;
}

/* Accept exactly one standard-ID data frame (32-bit identifier list). */
static app_error_t configure_filter(const node_config_t *config)
{
    CAN_FilterTypeDef filter = {0};

    filter.FilterMode = CAN_FILTERMODE_IDLIST;
    filter.FilterScale = CAN_FILTERSCALE_32BIT;
    filter.FilterFIFOAssignment = CAN_FILTER_FIFO0;
    filter.FilterActivation = CAN_FILTER_ENABLE;
    filter.FilterBank = config->filter_bank;
    filter.SlaveStartFilterBank = CAN2_FIRST_FILTER_BANK;
    filter.FilterIdHigh = (uint32_t)config->rx_id << STD_ID_FILTER_SHIFT;
    filter.FilterIdLow = 0U; /* IDE = 0 (standard), RTR = 0 (data). */
    /* A 32-bit list bank holds two IDs; repeat ours so ID 0 is not accepted. */
    filter.FilterMaskIdHigh = filter.FilterIdHigh;
    filter.FilterMaskIdLow = 0U;

    return (HAL_CAN_ConfigFilter(config->hcan, &filter) == HAL_OK) ? APP_OK : APP_ERR_HAL;
}

/* Overrides the CubeMX values so a wrong setting cannot reintroduce the race. */
static void unify_interrupt_priorities(void)
{
    static const IRQn_Type irqs[] = {CAN1_TX_IRQn, CAN1_RX0_IRQn, CAN1_SCE_IRQn,
                                     CAN2_TX_IRQn, CAN2_RX0_IRQn, CAN2_SCE_IRQn};

    for (size_t i = 0U; i < (sizeof(irqs) / sizeof(irqs[0])); i++) {
        HAL_NVIC_SetPriority(irqs[i], CAN_IRQ_PRIORITY, 0U);
    }
}

static app_error_t start_node(const node_config_t *config, node_state_t *state)
{
    if (HAL_CAN_Start(config->hcan) != HAL_OK) {
        return APP_ERR_HAL;
    }
    /* Only after a successful start: on a node in HAL error state the receive
     * interrupt could never be cleared and would fire forever. */
    if (HAL_CAN_ActivateNotification(config->hcan, NODE_INTERRUPTS) != HAL_OK) {
        return APP_ERR_HAL;
    }
    if (state->rx_hold) { /* A restart must not end a running hold test. */
        __HAL_CAN_DISABLE_IT(config->hcan, CAN_IT_RX_FIFO0_MSG_PENDING);
    }

    state->stats.started = true;
    return APP_OK;
}

app_error_t can_port_init(void)
{
    app_error_t result = APP_OK;

    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        s_state[i].stats = (can_port_stats_t){0};
        s_state[i].bus_off_seen = false;
        s_state[i].rx_hold = false;
        if (frame_queue_init(&s_state[i].rx_queue) != APP_OK) {
            return APP_ERR_PARAM;
        }
    }

    unify_interrupt_priorities();

    /* Filters are shared and pause reception while written: do both first. */
    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        if (configure_filter(&s_config[i]) != APP_OK) {
            return APP_ERR_HAL;
        }
    }

    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        if (start_node(&s_config[i], &s_state[i]) != APP_OK) {
            result = APP_ERR_HAL; /* Keep going: the other node may work. */
        }
    }

    return result;
}

/* Queue one frame if at least @p min_free mailboxes are free. */
static app_error_t send_frame(can_port_node_t node, const can_frame_t *frame, uint32_t min_free)
{
    CAN_TxHeaderTypeDef header = {0};
    uint32_t mailbox = 0U;

    if (!is_valid_node(node) || (frame == NULL) || (frame->id > STD_ID_MAX) ||
        (frame->dlc > CAN_FRAMES_DLC)) {
        return APP_ERR_PARAM;
    }
    if (!s_state[node].stats.started) {
        return APP_ERR_STATE;
    }
    if (HAL_CAN_GetTxMailboxesFreeLevel(s_config[node].hcan) < min_free) {
        s_state[node].stats.tx_rejected++;
        return APP_ERR_BUSY;
    }

    header.StdId = frame->id;
    header.IDE = CAN_ID_STD;
    header.RTR = CAN_RTR_DATA;
    header.DLC = frame->dlc;
    header.TransmitGlobalTime = DISABLE;

    if (HAL_CAN_AddTxMessage(s_config[node].hcan, &header, frame->data, &mailbox) != HAL_OK) {
        s_state[node].stats.tx_rejected++;
        return APP_ERR_HAL;
    }
    return APP_OK;
}

app_error_t can_port_send(can_port_node_t node, const can_frame_t *frame)
{
    return send_frame(node, frame, TX_MAILBOX_COUNT);
}

app_error_t can_port_send_extra(can_port_node_t node, const can_frame_t *frame)
{
    return send_frame(node, frame, 1U);
}

app_error_t can_port_recover(can_port_node_t node)
{
    if (!is_valid_node(node)) {
        return APP_ERR_PARAM;
    }

    /* No interrupts while the HAL state and the node state change. */
    s_state[node].stats.started = false;
    __HAL_CAN_DISABLE_IT(s_config[node].hcan, NODE_INTERRUPTS);

    /* Entering and leaving initialization mode starts bus-off recovery. Filters
     * are kept, they do not belong to the part reset by HAL_CAN_Init(). */
    if (HAL_CAN_Init(s_config[node].hcan) != HAL_OK) {
        return APP_ERR_HAL;
    }
    s_state[node].bus_off_seen = false;
    return start_node(&s_config[node], &s_state[node]);
}

app_error_t can_port_hold_rx(can_port_node_t node, bool hold)
{
    if (!is_valid_node(node)) {
        return APP_ERR_PARAM;
    }

    s_state[node].rx_hold = hold;
    if (hold) {
        __HAL_CAN_DISABLE_IT(s_config[node].hcan, CAN_IT_RX_FIFO0_MSG_PENDING);
    } else if (s_state[node].stats.started) {
        __HAL_CAN_ENABLE_IT(s_config[node].hcan, CAN_IT_RX_FIFO0_MSG_PENDING);
    } else {
        /* The next start enables the interrupt. */
    }
    return APP_OK;
}

app_error_t can_port_receive(can_port_node_t node, can_frame_t *frame)
{
    if (!is_valid_node(node)) {
        return APP_ERR_PARAM;
    }
    return frame_queue_pop(&s_state[node].rx_queue, frame);
}

app_error_t can_port_get_stats(can_port_node_t node, can_port_stats_t *stats)
{
    uint32_t primask;
    uint32_t esr;

    if (!is_valid_node(node) || (stats == NULL)) {
        return APP_ERR_PARAM;
    }

    primask = __get_PRIMASK();
    __disable_irq();
    *stats = s_state[node].stats;
    esr = s_config[node].hcan->Instance->ESR;
    __set_PRIMASK(primask);

    stats->tec = (uint8_t)((esr & CAN_ESR_TEC) >> CAN_ESR_TEC_Pos);
    stats->rec = (uint8_t)((esr & CAN_ESR_REC) >> CAN_ESR_REC_Pos);
    stats->error_passive = ((esr & CAN_ESR_EPVF) != 0U);
    stats->bus_off = ((esr & CAN_ESR_BOFF) != 0U);
    return APP_OK;
}

/* ---------- HAL callbacks (interrupt context) ---------- */

static void on_tx_complete(const CAN_HandleTypeDef *hcan)
{
    node_state_t *state = find_state(hcan);

    if (state == NULL) {
        return;
    }
    state->stats.last_tx_cycles = dwt_clock_cycles();
    state->stats.tx_frames++;
    state->bus_off_seen = false;
}

void HAL_CAN_TxMailbox0CompleteCallback(CAN_HandleTypeDef *hcan)
{
    on_tx_complete(hcan);
}

void HAL_CAN_TxMailbox1CompleteCallback(CAN_HandleTypeDef *hcan)
{
    on_tx_complete(hcan);
}

void HAL_CAN_TxMailbox2CompleteCallback(CAN_HandleTypeDef *hcan)
{
    on_tx_complete(hcan);
}

/* Reads one frame; the interrupt fires again if more are waiting. */
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
    node_state_t *state = find_state(hcan);
    CAN_RxHeaderTypeDef header = {0};
    can_frame_t frame = {.timestamp = dwt_clock_cycles()};

    if (state == NULL) {
        return;
    }
    if (HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &header, frame.data) != HAL_OK) {
        return;
    }

    frame.id = (uint16_t)header.StdId;
    frame.dlc = (uint8_t)header.DLC;
    state->bus_off_seen = false;

    if (frame_queue_push(&state->rx_queue, &frame) == APP_OK) {
        state->stats.rx_frames++;
    } else {
        state->stats.rx_dropped++;
    }
}

void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *hcan)
{
    node_state_t *state = find_state(hcan);
    uint32_t errors;

    if (state == NULL) {
        return;
    }

    errors = hcan->ErrorCode;
    /* The HAL accumulates error bits: clear them so each is counted once. */
    (void)HAL_CAN_ResetError(hcan);

    if ((errors & PROTOCOL_ERRORS) != 0U) {
        state->stats.bus_errors++;
    }
    if ((errors & TX_ERRORS) != 0U) {
        state->stats.tx_errors++;
    }
    if ((errors & HAL_CAN_ERROR_RX_FOV0) != 0U) {
        state->stats.rx_overrun++;
    }
    if (((errors & HAL_CAN_ERROR_BOF) != 0U) && !state->bus_off_seen) {
        state->stats.bus_off_count++;
        state->bus_off_seen = true;
    }
}
