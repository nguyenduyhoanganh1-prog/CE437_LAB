/**
 * @file  can_trace.h
 * @brief Records received frames with a microsecond time, for the UART trace.
 *
 * The time is taken by the MCU when a frame is received. It replaces a CAN
 * analyzer only partly: error frames and bit stuffing are not visible.
 */
#ifndef CAN_TRACE_H
#define CAN_TRACE_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "can_frames.h"
#include "can_port.h"

#define CAN_TRACE_CAPACITY (64U) /* Power of two. */

typedef struct {
    can_port_node_t node; /**< Receiving node. */
    can_frame_t frame;
    uint32_t time_us;  /**< Since the first frame after enabling. */
    uint32_t delta_us; /**< Since the previous frame of the same node, 0 if none. */
} can_trace_entry_t;

/**
 * @brief Reset the trace; it starts disabled.
 *
 * @return APP_OK, or APP_ERR_PARAM when @p cycles_per_us is zero.
 */
app_error_t can_trace_init(uint32_t cycles_per_us);

/** @brief Enabling clears old entries. Entries left when disabling can still be read. */
void can_trace_enable(bool enable);

bool can_trace_is_enabled(void);

/** @brief Store one received frame. Ignored while disabled; counted when full. */
void can_trace_record(can_port_node_t node, const can_frame_t *frame);

/**
 * @brief Read the oldest entry without removing it.
 *
 * @return APP_OK, APP_ERR_EMPTY or APP_ERR_PARAM.
 */
app_error_t can_trace_peek(can_trace_entry_t *entry);

/** @brief Remove the oldest entry, if any. */
void can_trace_discard(void);

/** @brief Entries lost because the buffer was full, since enabling. */
uint32_t can_trace_dropped(void);

#endif /* CAN_TRACE_H */
