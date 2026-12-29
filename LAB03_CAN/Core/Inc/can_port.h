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
#include "can_frames.h"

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
    uint32_t last_tx_cycles;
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
 * not request order, so stacking them could deliver counters out of sequence. */
app_error_t can_port_send(can_port_node_t node, const can_frame_t *frame);

/* Like can_port_send(), but may stack up to three frames. Test use only. */
app_error_t can_port_send_extra(can_port_node_t node, const can_frame_t *frame);

/* Re-initialize and restart one node, for example after bus-off.
 *
 * Takes at most about 30 ms when the hardware does not answer. A frame still
 * waiting in a mailbox is sent after the restart. */
app_error_t can_port_recover(can_port_node_t node);

/* Stop or resume reading the receive FIFO, to provoke an overrun. Test use only. */
app_error_t can_port_hold_rx(can_port_node_t node, bool hold);

/* Take the oldest received frame of a node. Never blocks. */
app_error_t can_port_receive(can_port_node_t node, can_frame_t *frame);

/* Copy a consistent snapshot of the statistics. Call from the main loop. */
app_error_t can_port_get_stats(can_port_node_t node, can_port_stats_t *stats);

#endif /* CAN_PORT_H */
