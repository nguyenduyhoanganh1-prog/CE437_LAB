/* Records received frames with a microsecond time, for the UART trace.
 *
 * The time is taken by the MCU when a frame is received. It replaces a CAN
 * analyzer only partly: error frames and bit stuffing are not visible. */
#ifndef CAN_TRACE_H
#define CAN_TRACE_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "can_frames.h"
#include "can_port.h"

#define CAN_TRACE_CAPACITY (64U) /* Power of two. */

typedef struct {
    can_port_node_t node;
    can_frame_t frame;
    uint32_t time_us;
    uint32_t delta_us;
} can_trace_entry_t;

/* Reset the trace; it starts disabled. */
app_error_t can_trace_init(uint32_t cycles_per_us);

/* Enabling clears old entries. Entries left when disabling can still be read. */
void can_trace_enable(bool enable);

bool can_trace_is_enabled(void);

/* Store one received frame. Ignored while disabled; counted when full. */
void can_trace_record(can_port_node_t node, const can_frame_t *frame);

/* Read the oldest entry without removing it. */
app_error_t can_trace_peek(can_trace_entry_t *entry);

/* Remove the oldest entry, if any. */
void can_trace_discard(void);

/* Entries lost because the buffer was full, since enabling. */
uint32_t can_trace_dropped(void);

#endif /* CAN_TRACE_H */
