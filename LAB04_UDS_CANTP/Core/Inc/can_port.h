/* CAN hardware layer: filters, start-up, non-blocking TX, queued RX, statistics.
 *
 * This is the only module that calls the HAL CAN driver.
 *
 * All six CAN interrupts (CAN1/CAN2 TX, RX0, SCE) share ONE preemption
 * priority, set by can_port_init(). The three vectors of a node run the same
 * HAL handler; if one could preempt another, they would race on the receive
 * FIFO, on the HAL ErrorCode and on the counters below. */
#ifndef CAN_PORT_H
#define CAN_PORT_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "can_frame.h"

typedef enum {
    CAN_PORT_NODE1 = 0,
    CAN_PORT_NODE2,
    CAN_PORT_NODE_COUNT
} can_port_node_t;

typedef struct {
    uint32_t rx_frames;
    uint32_t rx_dropped;
    uint32_t rx_overrun;
    uint32_t tx_frames;
    uint32_t tx_rejected;
    uint32_t tx_errors;
    uint32_t bus_errors;
    uint32_t bus_off_count;
    uint8_t tec;
    uint8_t rec;
    bool started;
    bool error_passive;
    bool bus_off;
} can_port_stats_t;

/* Configure filters, start both nodes and enable their interrupts.
 *
 * Call once, after MX_CAN1_Init() and MX_CAN2_Init(). If one node fails to
 * start, the other one is still tried; see can_port_stats_t::started. */
app_error_t can_port_init(void);

/* Queue one frame for transmission. Never blocks.
 *
 * Only one frame per node may be pending. Equal IDs are sent in mailbox order,
 * not request order, so stacking them could deliver segments out of sequence. */
app_error_t can_port_send(can_port_node_t node, const can_frame_t *frame);

/* True when no frame of the node is waiting for its acknowledge. */
bool can_port_tx_idle(can_port_node_t node);

/* Give up the frame that is still waiting in a mailbox, if any.
 *
 * Without this, a request sent into a broken bus would stay in the mailbox and
 * reach the ECU much later, when the bus works again. */
app_error_t can_port_abort_tx(can_port_node_t node);

/* Re-initialize and restart one node, for example after bus-off.
 *
 * Takes at most about 30 ms when the hardware does not answer. A frame still
 * waiting in a mailbox is sent after the restart. */
app_error_t can_port_recover(can_port_node_t node);

/* Take the oldest received frame of a node. Never blocks. */
app_error_t can_port_receive(can_port_node_t node, can_frame_t *frame);

/* Copy a consistent snapshot of the statistics. Call from the main loop. */
app_error_t can_port_get_stats(can_port_node_t node, can_port_stats_t *stats);

#endif /* CAN_PORT_H */
