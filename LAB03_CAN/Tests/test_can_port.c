/**
 * @file  test_can_port.c
 * @brief Host (PC) unit tests for frame_queue and can_port with a fake HAL.
 *
 * This file is NOT part of the firmware build. Run from the project root:
 *
 *   gcc -std=c11 -Wall -Wextra -Werror -ITests/fakes -ICore/Inc Tests/test_can_port.c Core/Src/can_port.c Core/Src/frame_queue.c Core/Src/can_frames.c Core/Src/crc8_j1850.c -o Tests/test_can_port.exe
 *   Tests/test_can_port.exe
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "can.h"
#include "can_port.h"
#include "dwt_clock.h"
#include "frame_queue.h"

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

/* ---------- Fake HAL ---------- */

static CAN_TypeDef s_can1_regs;
static CAN_TypeDef s_can2_regs;
CAN_HandleTypeDef hcan1 = {.Instance = &s_can1_regs};
CAN_HandleTypeDef hcan2 = {.Instance = &s_can2_regs};

static struct {
    CAN_FilterTypeDef filter[2];
    uint32_t filter_calls;
    uint32_t start_calls;
    bool filter_after_start;
    bool notify_before_start;
    uint32_t notifications[2];
    bool started[2];
    HAL_StatusTypeDef filter_result;
    HAL_StatusTypeDef start_result[2];
    HAL_StatusTypeDef notify_result;
    HAL_StatusTypeDef add_result;
    HAL_StatusTypeDef rx_result;
    uint32_t free_mailboxes;
    uint32_t add_calls;
    CAN_HandleTypeDef *add_handle;
    CAN_TxHeaderTypeDef tx_header;
    uint8_t tx_data[8];
    CAN_RxHeaderTypeDef rx_header;
    uint8_t rx_data[8];
    uint32_t primask;
    uint32_t disable_calls;
    uint32_t priority[128];
    bool priority_after_start;
    uint32_t cycles;
    uint32_t init_calls[2];
    HAL_StatusTypeDef init_result;
} fake;

uint32_t dwt_clock_cycles(void)
{
    return fake.cycles;
}

static size_t index_of(const CAN_HandleTypeDef *hcan)
{
    return (hcan == &hcan1) ? 0U : 1U;
}

HAL_StatusTypeDef HAL_CAN_ConfigFilter(CAN_HandleTypeDef *hcan, const CAN_FilterTypeDef *config)
{
    fake.filter[index_of(hcan)] = *config;
    fake.filter_calls++;
    fake.filter_after_start = fake.filter_after_start || (fake.start_calls > 0U);
    return fake.filter_result;
}

HAL_StatusTypeDef HAL_CAN_Init(CAN_HandleTypeDef *hcan)
{
    fake.init_calls[index_of(hcan)]++;
    CHECK(hcan->Instance->IER == 0U); /* Interrupts must be off meanwhile. */
    return fake.init_result;
}

HAL_StatusTypeDef HAL_CAN_Start(CAN_HandleTypeDef *hcan)
{
    fake.start_calls++;
    fake.started[index_of(hcan)] = (fake.start_result[index_of(hcan)] == HAL_OK);
    return fake.start_result[index_of(hcan)];
}

HAL_StatusTypeDef HAL_CAN_ActivateNotification(CAN_HandleTypeDef *hcan, uint32_t its)
{
    fake.notify_before_start = fake.notify_before_start || !fake.started[index_of(hcan)];
    fake.notifications[index_of(hcan)] = its;
    if (fake.notify_result == HAL_OK) {
        hcan->Instance->IER |= its;
    }
    return fake.notify_result;
}

HAL_StatusTypeDef HAL_CAN_AddTxMessage(CAN_HandleTypeDef *hcan, const CAN_TxHeaderTypeDef *header,
                                       const uint8_t data[], uint32_t *mailbox)
{
    fake.add_calls++;
    fake.add_handle = hcan;
    fake.tx_header = *header;
    memcpy(fake.tx_data, data, sizeof(fake.tx_data));
    *mailbox = 1U;
    return fake.add_result;
}

HAL_StatusTypeDef HAL_CAN_GetRxMessage(CAN_HandleTypeDef *hcan, uint32_t fifo,
                                       CAN_RxHeaderTypeDef *header, uint8_t data[])
{
    (void)hcan;
    CHECK(fifo == CAN_RX_FIFO0);
    *header = fake.rx_header;
    memcpy(data, fake.rx_data, sizeof(fake.rx_data));
    return fake.rx_result;
}

HAL_StatusTypeDef HAL_CAN_ResetError(CAN_HandleTypeDef *hcan)
{
    hcan->ErrorCode = HAL_CAN_ERROR_NONE;
    return HAL_OK;
}

uint32_t HAL_CAN_GetTxMailboxesFreeLevel(const CAN_HandleTypeDef *hcan)
{
    (void)hcan;
    return fake.free_mailboxes;
}

void HAL_NVIC_SetPriority(IRQn_Type irq, uint32_t preempt, uint32_t sub)
{
    CHECK(sub == 0U);
    fake.priority[irq] = preempt;
    fake.priority_after_start = fake.priority_after_start || (fake.start_calls > 0U);
}

uint32_t __get_PRIMASK(void) { return fake.primask; }
void __set_PRIMASK(uint32_t value) { fake.primask = value; }
void __disable_irq(void) { fake.primask = 1U; fake.disable_calls++; }

/* ---------- Helpers ---------- */

static void reset_fake(void)
{
    memset(&fake, 0, sizeof(fake));
    fake.free_mailboxes = 3U;
    s_can1_regs.ESR = 0U;
    s_can2_regs.ESR = 0U;
    s_can1_regs.IER = 0U;
    s_can2_regs.IER = 0U;
    hcan1.ErrorCode = 0U;
    hcan2.ErrorCode = 0U;
}

static void setup(void)
{
    reset_fake();
    CHECK(can_port_init() == APP_OK);
}

static can_port_stats_t stats_of(can_port_node_t node)
{
    can_port_stats_t stats;

    memset(&stats, 0xFF, sizeof(stats));
    CHECK(can_port_get_stats(node, &stats) == APP_OK);
    return stats;
}

static void receive_on(CAN_HandleTypeDef *hcan, uint16_t id, uint8_t first_byte)
{
    fake.rx_header = (CAN_RxHeaderTypeDef){.StdId = id, .DLC = 8U};
    memset(fake.rx_data, 0, sizeof(fake.rx_data));
    fake.rx_data[0] = first_byte;
    HAL_CAN_RxFifo0MsgPendingCallback(hcan);
}

static void raise_error(CAN_HandleTypeDef *hcan, uint32_t code)
{
    hcan->ErrorCode |= code;
    HAL_CAN_ErrorCallback(hcan);
}

/* ---------- frame_queue ---------- */

static void test_queue_keeps_order_and_reports_full_and_empty(void)
{
    static frame_queue_t queue;
    can_frame_t frame = {.id = 0x0A2U, .dlc = 8U, .data = {0}};
    can_frame_t out = {0};

    CHECK(frame_queue_init(&queue) == APP_OK);
    CHECK(frame_queue_pop(&queue, &out) == APP_ERR_EMPTY);
    for (uint8_t i = 0U; i < FRAME_QUEUE_CAPACITY; i++) {
        frame.data[0] = i;
        CHECK(frame_queue_push(&queue, &frame) == APP_OK);
    }
    CHECK(frame_queue_push(&queue, &frame) == APP_ERR_FULL);
    for (uint8_t i = 0U; i < FRAME_QUEUE_CAPACITY; i++) {
        CHECK(frame_queue_pop(&queue, &out) == APP_OK);
        CHECK(out.data[0] == i);
        CHECK((out.id == 0x0A2U) && (out.dlc == 8U));
    }
    CHECK(frame_queue_pop(&queue, &out) == APP_ERR_EMPTY);
}

static void test_queue_survives_index_wrap(void)
{
    static frame_queue_t queue;
    can_frame_t frame = {0};
    can_frame_t out = {0};

    CHECK(frame_queue_init(&queue) == APP_OK);
    for (uint32_t i = 0U; i < 1000U; i++) { /* 8-bit indices wrap several times. */
        frame.data[0] = (uint8_t)i;
        frame.data[1] = (uint8_t)(i >> 8U);
        CHECK(frame_queue_push(&queue, &frame) == APP_OK);
        CHECK(frame_queue_pop(&queue, &out) == APP_OK);
        CHECK(memcmp(&frame, &out, sizeof(frame)) == 0);
    }
}

static void test_queue_full_across_index_wrap(void)
{
    static frame_queue_t queue;
    can_frame_t frame = {0};

    CHECK(frame_queue_init(&queue) == APP_OK);
    for (uint32_t i = 0U; i < 250U; i++) {
        CHECK(frame_queue_push(&queue, &frame) == APP_OK);
        CHECK(frame_queue_pop(&queue, &frame) == APP_OK);
    }
    for (uint32_t i = 0U; i < FRAME_QUEUE_CAPACITY; i++) {
        CHECK(frame_queue_push(&queue, &frame) == APP_OK);
    }
    CHECK(frame_queue_push(&queue, &frame) == APP_ERR_FULL);
}

static void test_queue_rejects_null(void)
{
    static frame_queue_t queue;
    can_frame_t frame = {0};

    CHECK(frame_queue_init(NULL) == APP_ERR_PARAM);
    CHECK(frame_queue_push(NULL, &frame) == APP_ERR_PARAM);
    CHECK(frame_queue_push(&queue, NULL) == APP_ERR_PARAM);
    CHECK(frame_queue_pop(NULL, &frame) == APP_ERR_PARAM);
    CHECK(frame_queue_pop(&queue, NULL) == APP_ERR_PARAM);
}

/* ---------- can_port: start-up ---------- */

static void check_filter(const CAN_FilterTypeDef *filter, uint32_t id, uint32_t bank)
{
    CHECK(filter->FilterMode == CAN_FILTERMODE_IDLIST);
    CHECK(filter->FilterScale == CAN_FILTERSCALE_32BIT);
    CHECK(filter->FilterFIFOAssignment == CAN_FILTER_FIFO0);
    CHECK(filter->FilterActivation == CAN_FILTER_ENABLE);
    CHECK(filter->FilterBank == bank);
    CHECK(filter->SlaveStartFilterBank == 14U);
    CHECK(filter->FilterIdHigh == (id << 5U));
    CHECK(filter->FilterIdLow == 0U);
    CHECK(filter->FilterMaskIdHigh == (id << 5U)); /* Second list entry, same ID. */
    CHECK(filter->FilterMaskIdLow == 0U);
}

static void test_init_configures_filters_then_starts(void)
{
    const uint32_t expected_its =
        CAN_IT_TX_MAILBOX_EMPTY | CAN_IT_RX_FIFO0_MSG_PENDING | CAN_IT_RX_FIFO0_OVERRUN |
        CAN_IT_ERROR_WARNING | CAN_IT_ERROR_PASSIVE | CAN_IT_BUSOFF | CAN_IT_LAST_ERROR_CODE |
        CAN_IT_ERROR;

    setup();
    check_filter(&fake.filter[0], 0x0A2U, 0U);
    check_filter(&fake.filter[1], 0x012U, 14U);
    CHECK(fake.filter_calls == 2U);
    CHECK(fake.start_calls == 2U);
    CHECK(!fake.filter_after_start);
    CHECK(!fake.notify_before_start);
    CHECK(fake.notifications[0] == expected_its);
    CHECK(fake.notifications[1] == expected_its);
    CHECK(stats_of(CAN_PORT_NODE1).started && stats_of(CAN_PORT_NODE2).started);
}

static void test_init_gives_all_can_interrupts_one_priority(void)
{
    static const IRQn_Type irqs[] = {CAN1_TX_IRQn, CAN1_RX0_IRQn, CAN1_SCE_IRQn,
                                     CAN2_TX_IRQn, CAN2_RX0_IRQn, CAN2_SCE_IRQn};

    setup();
    for (size_t i = 0U; i < (sizeof(irqs) / sizeof(irqs[0])); i++) {
        CHECK(fake.priority[irqs[i]] == 1U);
    }
    CHECK(!fake.priority_after_start);
}

static void test_init_filter_failure_starts_nothing(void)
{
    reset_fake();
    fake.filter_result = HAL_ERROR;
    CHECK(can_port_init() == APP_ERR_HAL);
    CHECK(fake.start_calls == 0U);
    CHECK(!stats_of(CAN_PORT_NODE1).started);
}

static void test_init_one_node_failing_keeps_the_other(void)
{
    const can_frame_t frame = {.id = 0x012U, .dlc = 8U, .data = {0}};

    reset_fake();
    fake.start_result[0] = HAL_ERROR;
    CHECK(can_port_init() == APP_ERR_HAL);
    CHECK(fake.notifications[0] == 0U); /* Never enable IRQs on a dead node. */
    CHECK(!stats_of(CAN_PORT_NODE1).started);
    CHECK(stats_of(CAN_PORT_NODE2).started);
    CHECK(can_port_send(CAN_PORT_NODE1, &frame) == APP_ERR_STATE);
    CHECK(can_port_send(CAN_PORT_NODE2, &frame) == APP_OK);
}

static void test_init_notification_failure(void)
{
    reset_fake();
    fake.notify_result = HAL_ERROR;
    CHECK(can_port_init() == APP_ERR_HAL);
    CHECK(!stats_of(CAN_PORT_NODE1).started);
}

static void test_init_clears_old_state(void)
{
    can_frame_t out = {0};

    setup();
    receive_on(&hcan1, 0x0A2U, 1U);
    CHECK(stats_of(CAN_PORT_NODE1).rx_frames == 1U);
    setup();
    CHECK(stats_of(CAN_PORT_NODE1).rx_frames == 0U);
    CHECK(can_port_receive(CAN_PORT_NODE1, &out) == APP_ERR_EMPTY);
}

/* ---------- can_port: transmit ---------- */

static void test_send_fills_hal_header(void)
{
    const can_frame_t frame = {.id = 0x0A2U, .dlc = 8U, .data = {0x12, 0x34, 0, 0, 0, 0, 3, 0}};

    setup();
    CHECK(can_port_send(CAN_PORT_NODE2, &frame) == APP_OK);
    CHECK(fake.add_handle == &hcan2);
    CHECK(fake.tx_header.StdId == 0x0A2U);
    CHECK(fake.tx_header.IDE == CAN_ID_STD);
    CHECK(fake.tx_header.RTR == CAN_RTR_DATA);
    CHECK(fake.tx_header.DLC == 8U);
    CHECK(fake.tx_header.TransmitGlobalTime == DISABLE);
    CHECK(memcmp(fake.tx_data, frame.data, sizeof(frame.data)) == 0);
    CHECK(can_port_send(CAN_PORT_NODE1, &frame) == APP_OK);
    CHECK(fake.add_handle == &hcan1);
}

static void test_send_is_busy_while_a_frame_is_pending(void)
{
    const can_frame_t frame = {.id = 0x0A2U, .dlc = 8U, .data = {0}};

    setup();
    fake.free_mailboxes = 2U;
    CHECK(can_port_send(CAN_PORT_NODE2, &frame) == APP_ERR_BUSY);
    CHECK(fake.add_calls == 0U);
    CHECK(stats_of(CAN_PORT_NODE2).tx_rejected == 1U);
    fake.free_mailboxes = 3U;
    CHECK(can_port_send(CAN_PORT_NODE2, &frame) == APP_OK);
}

static void test_send_reports_hal_failure_and_bad_arguments(void)
{
    const can_frame_t good = {.id = 0x0A2U, .dlc = 8U, .data = {0}};
    const can_frame_t wide_id = {.id = 0x800U, .dlc = 8U, .data = {0}};
    const can_frame_t long_dlc = {.id = 0x0A2U, .dlc = 9U, .data = {0}};

    setup();
    fake.add_result = HAL_ERROR;
    CHECK(can_port_send(CAN_PORT_NODE2, &good) == APP_ERR_HAL);
    CHECK(stats_of(CAN_PORT_NODE2).tx_rejected == 1U);
    CHECK(can_port_send(CAN_PORT_NODE2, NULL) == APP_ERR_PARAM);
    CHECK(can_port_send(CAN_PORT_NODE_COUNT, &good) == APP_ERR_PARAM);
    CHECK(can_port_send(CAN_PORT_NODE2, &wide_id) == APP_ERR_PARAM);
    CHECK(can_port_send(CAN_PORT_NODE2, &long_dlc) == APP_ERR_PARAM);
}

static void test_tx_complete_counts_every_mailbox(void)
{
    setup();
    HAL_CAN_TxMailbox0CompleteCallback(&hcan2);
    HAL_CAN_TxMailbox1CompleteCallback(&hcan2);
    fake.cycles = 0x12345678U;
    HAL_CAN_TxMailbox2CompleteCallback(&hcan2);
    CHECK(stats_of(CAN_PORT_NODE2).last_tx_cycles == 0x12345678U);
    CHECK(stats_of(CAN_PORT_NODE1).last_tx_cycles == 0U);
    CHECK(stats_of(CAN_PORT_NODE2).tx_frames == 3U);
    CHECK(stats_of(CAN_PORT_NODE1).tx_frames == 0U);
}

/* ---------- can_port: receive ---------- */

static void test_receive_is_routed_per_node(void)
{
    can_frame_t out = {0};

    setup();
    receive_on(&hcan1, 0x0A2U, 0x11U);
    receive_on(&hcan2, 0x012U, 0x22U);
    CHECK(can_port_receive(CAN_PORT_NODE1, &out) == APP_OK);
    CHECK((out.id == 0x0A2U) && (out.dlc == 8U) && (out.data[0] == 0x11U));
    CHECK(can_port_receive(CAN_PORT_NODE1, &out) == APP_ERR_EMPTY);
    CHECK(can_port_receive(CAN_PORT_NODE2, &out) == APP_OK);
    CHECK((out.id == 0x012U) && (out.data[0] == 0x22U));
}

static void test_receive_counts_dropped_frames(void)
{
    setup();
    for (uint8_t i = 0U; i < (FRAME_QUEUE_CAPACITY + 3U); i++) {
        receive_on(&hcan1, 0x0A2U, i);
    }
    CHECK(stats_of(CAN_PORT_NODE1).rx_frames == FRAME_QUEUE_CAPACITY);
    CHECK(stats_of(CAN_PORT_NODE1).rx_dropped == 3U);
}

static void test_receive_ignores_hal_failure_and_unknown_handle(void)
{
    CAN_HandleTypeDef other = {.Instance = &s_can1_regs};
    can_frame_t out = {0};

    setup();
    fake.rx_result = HAL_ERROR;
    receive_on(&hcan1, 0x0A2U, 1U);
    fake.rx_result = HAL_OK;
    receive_on(&other, 0x0A2U, 1U);
    HAL_CAN_TxMailbox0CompleteCallback(&other);
    HAL_CAN_ErrorCallback(&other);
    CHECK(can_port_receive(CAN_PORT_NODE1, &out) == APP_ERR_EMPTY);
    CHECK(can_port_receive(CAN_PORT_NODE1, NULL) == APP_ERR_PARAM);
    CHECK(can_port_receive(CAN_PORT_NODE_COUNT, &out) == APP_ERR_PARAM);
}

/* ---------- can_port: errors ---------- */

static void test_error_callback_sorts_errors(void)
{
    static const uint32_t receive_side[] = {HAL_CAN_ERROR_STF, HAL_CAN_ERROR_FOR,
                                            HAL_CAN_ERROR_CRC};
    static const uint32_t transmit_side[] = {HAL_CAN_ERROR_ACK, HAL_CAN_ERROR_BR,
                                             HAL_CAN_ERROR_BD};
    static const uint32_t not_errors[] = {HAL_CAN_ERROR_EPV, HAL_CAN_ERROR_TX_ALST0,
                                          HAL_CAN_ERROR_TX_ALST1, HAL_CAN_ERROR_TX_ALST2};

    setup();
    for (size_t i = 0U; i < 3U; i++) {
        raise_error(&hcan1, receive_side[i]);
        raise_error(&hcan1, transmit_side[i]);
    }
    CHECK(stats_of(CAN_PORT_NODE1).bus_errors == 6U);
    CHECK(stats_of(CAN_PORT_NODE1).tx_errors == 3U);

    raise_error(&hcan1, HAL_CAN_ERROR_TX_TERR0);
    raise_error(&hcan1, HAL_CAN_ERROR_TX_TERR1);
    raise_error(&hcan1, HAL_CAN_ERROR_TX_TERR2);
    CHECK(stats_of(CAN_PORT_NODE1).tx_errors == 6U);

    /* One event reported through two flags is still one transmit error. */
    raise_error(&hcan1, HAL_CAN_ERROR_ACK | HAL_CAN_ERROR_TX_TERR0);
    CHECK(stats_of(CAN_PORT_NODE1).tx_errors == 7U);
    CHECK(stats_of(CAN_PORT_NODE1).bus_errors == 7U);

    for (size_t i = 0U; i < 4U; i++) { /* Losing arbitration is normal. */
        raise_error(&hcan1, not_errors[i]);
    }
    CHECK(stats_of(CAN_PORT_NODE1).tx_errors == 7U);
    CHECK(stats_of(CAN_PORT_NODE1).bus_errors == 7U);

    raise_error(&hcan1, HAL_CAN_ERROR_RX_FOV0);
    CHECK(stats_of(CAN_PORT_NODE1).rx_overrun == 1U);
    CHECK(stats_of(CAN_PORT_NODE2).bus_errors == 0U);
    CHECK(hcan1.ErrorCode == HAL_CAN_ERROR_NONE); /* Or it would be counted twice. */
}

static void test_bus_off_is_counted_once_per_entry(void)
{
    setup();
    raise_error(&hcan2, HAL_CAN_ERROR_BOF);
    raise_error(&hcan2, HAL_CAN_ERROR_BOF); /* Still the same bus-off. */
    CHECK(stats_of(CAN_PORT_NODE2).bus_off_count == 1U);
    HAL_CAN_TxMailbox0CompleteCallback(&hcan2); /* Alive again. */
    raise_error(&hcan2, HAL_CAN_ERROR_BOF);
    CHECK(stats_of(CAN_PORT_NODE2).bus_off_count == 2U);
    receive_on(&hcan2, 0x012U, 0U); /* Reception also proves recovery. */
    raise_error(&hcan2, HAL_CAN_ERROR_BOF);
    CHECK(stats_of(CAN_PORT_NODE2).bus_off_count == 3U);
}

static void test_stats_decode_error_register(void)
{
    can_port_stats_t stats;

    setup();
    s_can1_regs.ESR = (0x5AU << 16U) | (0xA5U << 24U) | CAN_ESR_EPVF;
    stats = stats_of(CAN_PORT_NODE1);
    CHECK((stats.tec == 0x5AU) && (stats.rec == 0xA5U));
    CHECK(stats.error_passive && !stats.bus_off);
    s_can1_regs.ESR = CAN_ESR_BOFF;
    stats = stats_of(CAN_PORT_NODE1);
    CHECK(!stats.error_passive && stats.bus_off);
}

static void test_stats_restore_interrupt_mask(void)
{
    can_port_stats_t stats;

    setup();
    fake.primask = 0U;
    (void)stats_of(CAN_PORT_NODE1);
    CHECK(fake.primask == 0U);
    CHECK(fake.disable_calls > 0U);
    fake.primask = 1U; /* Caller already masked interrupts: keep them masked. */
    (void)stats_of(CAN_PORT_NODE1);
    CHECK(fake.primask == 1U);
    CHECK(can_port_get_stats(CAN_PORT_NODE1, NULL) == APP_ERR_PARAM);
    CHECK(can_port_get_stats(CAN_PORT_NODE_COUNT, &stats) == APP_ERR_PARAM);
}

/* ---------- can_port: recovery and test helpers ---------- */

static void test_recover_restarts_only_that_node(void)
{
    const can_frame_t frame = {.id = 0x0A2U, .dlc = 8U, .data = {0}};
    uint32_t starts;

    setup();
    raise_error(&hcan2, HAL_CAN_ERROR_BOF);
    starts = fake.start_calls;
    CHECK(can_port_recover(CAN_PORT_NODE2) == APP_OK);
    CHECK((fake.init_calls[1] == 1U) && (fake.init_calls[0] == 0U));
    CHECK(fake.start_calls == (starts + 1U));
    CHECK(s_can2_regs.IER != 0U); /* Interrupts are back. */
    CHECK(stats_of(CAN_PORT_NODE2).started);
    CHECK(can_port_send(CAN_PORT_NODE2, &frame) == APP_OK);
    raise_error(&hcan2, HAL_CAN_ERROR_BOF); /* A new bus-off counts again. */
    CHECK(stats_of(CAN_PORT_NODE2).bus_off_count == 2U);
}

static void test_failed_recover_leaves_the_node_silent(void)
{
    const can_frame_t frame = {.id = 0x0A2U, .dlc = 8U, .data = {0}};

    setup();
    fake.init_result = HAL_ERROR;
    CHECK(can_port_recover(CAN_PORT_NODE2) == APP_ERR_HAL);
    CHECK(!stats_of(CAN_PORT_NODE2).started);
    CHECK(s_can2_regs.IER == 0U);
    CHECK(can_port_send(CAN_PORT_NODE2, &frame) == APP_ERR_STATE);

    fake.init_result = HAL_OK;
    fake.start_result[1] = HAL_ERROR;
    CHECK(can_port_recover(CAN_PORT_NODE2) == APP_ERR_HAL);
    CHECK(s_can2_regs.IER == 0U); /* Or the receive interrupt could storm. */

    fake.start_result[1] = HAL_OK;
    CHECK(can_port_recover(CAN_PORT_NODE2) == APP_OK);
    CHECK(stats_of(CAN_PORT_NODE2).started);
    CHECK(can_port_recover(CAN_PORT_NODE_COUNT) == APP_ERR_PARAM);
}

static void test_send_extra_may_stack_frames(void)
{
    const can_frame_t frame = {.id = 0x700U, .dlc = 8U, .data = {0}};

    setup();
    fake.free_mailboxes = 1U;
    CHECK(can_port_send(CAN_PORT_NODE1, &frame) == APP_ERR_BUSY);
    CHECK(can_port_send_extra(CAN_PORT_NODE1, &frame) == APP_OK);
    fake.free_mailboxes = 0U;
    CHECK(can_port_send_extra(CAN_PORT_NODE1, &frame) == APP_ERR_BUSY);
}

static void test_hold_rx_masks_only_the_receive_interrupt(void)
{
    uint32_t before;

    setup();
    before = s_can1_regs.IER;
    CHECK(can_port_hold_rx(CAN_PORT_NODE1, true) == APP_OK);
    CHECK(s_can1_regs.IER == (before & ~CAN_IT_RX_FIFO0_MSG_PENDING));
    CHECK(can_port_hold_rx(CAN_PORT_NODE1, false) == APP_OK);
    CHECK(s_can1_regs.IER == before);
    CHECK(can_port_hold_rx(CAN_PORT_NODE_COUNT, true) == APP_ERR_PARAM);

    fake.init_result = HAL_ERROR; /* Never unmask a node that is not running. */
    CHECK(can_port_recover(CAN_PORT_NODE1) == APP_ERR_HAL);
    CHECK(can_port_hold_rx(CAN_PORT_NODE1, false) == APP_OK);
    CHECK(s_can1_regs.IER == 0U);
}

static void test_hold_rx_survives_a_recovery(void)
{
    setup();
    CHECK(can_port_hold_rx(CAN_PORT_NODE1, true) == APP_OK);
    CHECK(can_port_recover(CAN_PORT_NODE1) == APP_OK);
    CHECK((s_can1_regs.IER & CAN_IT_RX_FIFO0_MSG_PENDING) == 0U);
    CHECK((s_can1_regs.IER & CAN_IT_BUSOFF) != 0U);
    CHECK(can_port_hold_rx(CAN_PORT_NODE1, false) == APP_OK);
    CHECK((s_can1_regs.IER & CAN_IT_RX_FIFO0_MSG_PENDING) != 0U);
    CHECK(can_port_recover(CAN_PORT_NODE1) == APP_OK);
    CHECK((s_can1_regs.IER & CAN_IT_RX_FIFO0_MSG_PENDING) != 0U);

    CHECK(can_port_hold_rx(CAN_PORT_NODE1, true) == APP_OK);
    CHECK(can_port_init() == APP_OK);
    CHECK((s_can1_regs.IER & CAN_IT_RX_FIFO0_MSG_PENDING) != 0U); /* Init ends a hold. */
}

static void test_received_frames_carry_a_timestamp(void)
{
    can_frame_t out = {0};

    setup();
    fake.cycles = 0xCAFE1234U;
    receive_on(&hcan1, 0x0A2U, 1U);
    CHECK(can_port_receive(CAN_PORT_NODE1, &out) == APP_OK);
    CHECK(out.timestamp == 0xCAFE1234U);
}

int main(void)
{
    test_recover_restarts_only_that_node();
    test_failed_recover_leaves_the_node_silent();
    test_send_extra_may_stack_frames();
    test_hold_rx_masks_only_the_receive_interrupt();
    test_hold_rx_survives_a_recovery();
    test_received_frames_carry_a_timestamp();
    test_queue_keeps_order_and_reports_full_and_empty();
    test_queue_survives_index_wrap();
    test_queue_full_across_index_wrap();
    test_queue_rejects_null();
    test_init_configures_filters_then_starts();
    test_init_gives_all_can_interrupts_one_priority();
    test_init_filter_failure_starts_nothing();
    test_init_one_node_failing_keeps_the_other();
    test_init_notification_failure();
    test_init_clears_old_state();
    test_send_fills_hal_header();
    test_send_is_busy_while_a_frame_is_pending();
    test_send_reports_hal_failure_and_bad_arguments();
    test_tx_complete_counts_every_mailbox();
    test_receive_is_routed_per_node();
    test_receive_counts_dropped_frames();
    test_receive_ignores_hal_failure_and_unknown_handle();
    test_error_callback_sorts_errors();
    test_bus_off_is_counted_once_per_entry();
    test_stats_decode_error_register();
    test_stats_restore_interrupt_mask();

    printf("%lu checks, %lu failures\n", (unsigned long)s_checks, (unsigned long)s_failures);
    return (s_failures == 0U) ? 0 : 1;
}
