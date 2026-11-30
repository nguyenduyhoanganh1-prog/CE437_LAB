/**
 * @file  can_trace.c
 * @brief Records received frames with a microsecond time.
 *
 * Used from the main loop only, so no interrupt protection is needed.
 */
#include "can_trace.h"

#include <stddef.h>
#include <string.h>

#define INDEX_MASK (CAN_TRACE_CAPACITY - 1U)

_Static_assert((CAN_TRACE_CAPACITY & INDEX_MASK) == 0U, "capacity must be a power of two");

typedef struct {
    can_trace_entry_t entries[CAN_TRACE_CAPACITY];
    uint32_t head; /* Free-running. */
    uint32_t tail; /* Free-running. */
    uint32_t dropped;
    uint32_t cycles_per_us;
    uint32_t last_cycles;
    uint64_t total_cycles; /* Wide, so the time continues when the counter wraps. */
    uint32_t last_time_us[CAN_PORT_NODE_COUNT];
    bool seen[CAN_PORT_NODE_COUNT];
    bool has_first;
    bool enabled;
} trace_t;

static trace_t s_trace;

/* Not "s_trace = (trace_t){...}": that would build the whole buffer on the stack. */
static void reset(uint32_t cycles_per_us)
{
    (void)memset(&s_trace, 0, sizeof(s_trace));
    s_trace.cycles_per_us = cycles_per_us;
}

app_error_t can_trace_init(uint32_t cycles_per_us)
{
    if (cycles_per_us == 0U) {
        return APP_ERR_PARAM;
    }

    reset(cycles_per_us);
    return APP_OK;
}

void can_trace_enable(bool enable)
{
    if (enable) {
        reset(s_trace.cycles_per_us);
    }
    s_trace.enabled = enable;
}

bool can_trace_is_enabled(void)
{
    return s_trace.enabled;
}

/* Time since the first frame. Frames arrive in order, less than 25 s apart. */
static uint32_t advance_time_us(uint32_t cycles)
{
    if (s_trace.has_first) {
        s_trace.total_cycles += (uint32_t)(cycles - s_trace.last_cycles);
    }
    s_trace.has_first = true;
    s_trace.last_cycles = cycles;
    return (uint32_t)(s_trace.total_cycles / s_trace.cycles_per_us);
}

void can_trace_record(can_port_node_t node, const can_frame_t *frame)
{
    uint32_t time_us;
    uint32_t delta_us = 0U;

    if (!s_trace.enabled || (s_trace.cycles_per_us == 0U) || (frame == NULL) ||
        ((uint32_t)node >= (uint32_t)CAN_PORT_NODE_COUNT)) {
        return;
    }

    /* Keep the time going even for an entry that does not fit. */
    time_us = advance_time_us(frame->timestamp);
    if (s_trace.seen[node]) {
        delta_us = time_us - s_trace.last_time_us[node];
    }
    s_trace.seen[node] = true;
    s_trace.last_time_us[node] = time_us;

    if ((uint32_t)(s_trace.head - s_trace.tail) >= CAN_TRACE_CAPACITY) {
        s_trace.dropped++;
        return;
    }
    s_trace.entries[s_trace.head & INDEX_MASK] = (can_trace_entry_t){
        .node = node, .frame = *frame, .time_us = time_us, .delta_us = delta_us};
    s_trace.head++;
}

app_error_t can_trace_peek(can_trace_entry_t *entry)
{
    if (entry == NULL) {
        return APP_ERR_PARAM;
    }
    if (s_trace.head == s_trace.tail) {
        return APP_ERR_EMPTY;
    }

    *entry = s_trace.entries[s_trace.tail & INDEX_MASK];
    return APP_OK;
}

void can_trace_discard(void)
{
    if (s_trace.head != s_trace.tail) {
        s_trace.tail++;
    }
}

uint32_t can_trace_dropped(void)
{
    return s_trace.dropped;
}
