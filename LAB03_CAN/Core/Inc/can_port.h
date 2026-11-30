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
#include "can_frames.h"

typedef enum {
    CAN_PORT_NODE1 = 0, /**< CAN1, practice node, receives 0x0A2. */
    CAN_PORT_NODE2,     /**< CAN2, verification node, receives 0x012. */
    CAN_PORT_NODE_COUNT
} can_port_node_t;

typedef struct {
    uint32_t rx_frames;     /**< Frames stored in the receive queue. */
    uint32_t rx_dropped;    /**< Frames lost because the software queue was full. */
    uint32_t rx_overrun;    /**< Hardware FIFO overrun events. */
    uint32_t tx_frames;     /**< Frames sent and acknowledged on the bus. */
    uint32_t tx_rejected;   /**< Send requests refused. */
    uint32_t tx_errors;     /**< Transmit-side events: missing ACK or bit error. */
    uint32_t bus_errors;    /**< All stuff, form, ACK, bit and CRC error events. */
    uint32_t bus_off_count; /**< Number of times the node entered bus-off. */
    uint32_t last_tx_cycles; /**< Cycle count when the newest frame was sent. */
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
 * not request order, so stacking them could deliver counters out of sequence.
 *
 * @return APP_OK, APP_ERR_BUSY (previous frame still pending), APP_ERR_STATE
 *         (node not started), APP_ERR_HAL or APP_ERR_PARAM.
 */
app_error_t can_port_send(can_port_node_t node, const can_frame_t *frame);

/**
 * @brief Like can_port_send(), but may stack up to three frames. Test use only.
 */
app_error_t can_port_send_extra(can_port_node_t node, const can_frame_t *frame);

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
 * @brief Stop or resume reading the receive FIFO, to provoke an overrun. Test use only.
 *
 * @return APP_OK, or APP_ERR_PARAM.
 */
app_error_t can_port_hold_rx(can_port_node_t node, bool hold);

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
