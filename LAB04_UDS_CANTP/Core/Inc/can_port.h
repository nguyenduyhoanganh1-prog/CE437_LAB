/**
 * @file  can_port.h
 * @brief CAN hardware layer: filters, start-up, non-blocking TX, queued RX, statistics.
 *
 * This is the only module that calls the HAL CAN driver.
 *
 * All six CAN interrupts (CAN1/CAN2 TX, RX0, SCE) share ONE preemption
 * priority, set by can_port_init(). The three vectors of a node run the same
 * HAL handler; if one could preempt another, they would race on the receive
 * FIFO, on the HAL ErrorCode and on the counters below.
 */
#ifndef CAN_PORT_H
#define CAN_PORT_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "can_frame.h"

typedef enum {
    CAN_PORT_NODE1 = 0, /**< CAN1, Tester: sends 0x712, receives 0x7A2. */
    CAN_PORT_NODE2,     /**< CAN2, ECU: sends 0x7A2, receives 0x712. */
    CAN_PORT_NODE_COUNT
} can_port_node_t;

typedef struct {
    uint32_t rx_frames;     /**< Frames stored in the receive queue. */
    uint32_t rx_dropped;    /**< Frames lost because the software queue was full. */
    uint32_t rx_overrun;    /**< Hardware FIFO overrun events. */
    uint32_t tx_frames;     /**< Frames sent and acknowledged on the bus. */
    uint32_t tx_rejected;   /**< Send requests refused by the HAL. */
    uint32_t tx_errors;     /**< Transmit-side events: missing ACK or bit error. */
    uint32_t bus_errors;    /**< All stuff, form, ACK, bit and CRC error events. */
    uint32_t bus_off_count; /**< Number of times the node entered bus-off. */
    uint8_t tec;            /**< Transmit error counter (hardware). */
    uint8_t rec;            /**< Receive error counter (hardware). */
    bool started;           /**< Node is participating on the bus. */
    bool error_passive;     /**< TEC or REC is above 127. */
    bool bus_off;           /**< Node is currently disconnected by bus-off. */
} can_port_stats_t;

/**
 * @brief Configure filters, start both nodes and enable their interrupts.
 *
 * Call once, after MX_CAN1_Init() and MX_CAN2_Init(). If one node fails to
 * start, the other one is still tried; see can_port_stats_t::started.
 *
 * @return APP_OK if both nodes are running, otherwise APP_ERR_HAL.
 */
app_error_t can_port_init(void);

/**
 * @brief Queue one frame for transmission. Never blocks.
 *
 * Only one frame per node may be pending. Equal IDs are sent in mailbox order,
 * not request order, so stacking them could deliver segments out of sequence.
 *
 * @return APP_OK, APP_ERR_BUSY (previous frame still pending), APP_ERR_STATE
 *         (node not started), APP_ERR_HAL or APP_ERR_PARAM.
 */
app_error_t can_port_send(can_port_node_t node, const can_frame_t *frame);

/** @brief True when no frame of the node is waiting for its acknowledge. */
bool can_port_tx_idle(can_port_node_t node);

/**
 * @brief Give up the frame that is still waiting in a mailbox, if any.
 *
 * Without this, a request sent into a broken bus would stay in the mailbox and
 * reach the ECU much later, when the bus works again.
 *
 * @return APP_OK, APP_ERR_HAL or APP_ERR_PARAM.
 */
app_error_t can_port_abort_tx(can_port_node_t node);

/**
 * @brief Re-initialize and restart one node, for example after bus-off.
 *
 * Takes at most about 30 ms when the hardware does not answer. A frame still
 * waiting in a mailbox is sent after the restart.
 *
 * @return APP_OK, APP_ERR_HAL or APP_ERR_PARAM.
 */
app_error_t can_port_recover(can_port_node_t node);

/**
 * @brief Take the oldest received frame of a node. Never blocks.
 *
 * @return APP_OK, APP_ERR_EMPTY or APP_ERR_PARAM.
 */
app_error_t can_port_receive(can_port_node_t node, can_frame_t *frame);

/**
 * @brief Copy a consistent snapshot of the statistics. Call from the main loop.
 *
 * @return APP_OK, or APP_ERR_PARAM.
 */
app_error_t can_port_get_stats(can_port_node_t node, can_port_stats_t *stats);

#endif /* CAN_PORT_H */
