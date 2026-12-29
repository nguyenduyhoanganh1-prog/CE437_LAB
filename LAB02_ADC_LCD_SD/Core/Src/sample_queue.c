/**
 * @file  sample_queue.c
 * @brief Single-producer / single-consumer queue of ADC blocks.
 *
 * Free-running indices: (head - tail) is the fill level, also after a wrap.
 */
#include "sample_queue.h"

#include <stdatomic.h>
#include <stddef.h>
#include <string.h>

#define INDEX_MASK (SAMPLE_QUEUE_BLOCKS - 1U)

_Static_assert((SAMPLE_QUEUE_BLOCKS & INDEX_MASK) == 0U, "Queue size must be a power of two");

static sample_block_t s_blocks[SAMPLE_QUEUE_BLOCKS];
static volatile uint32_t s_head; /* Written by the interrupt. */
static volatile uint32_t s_tail; /* Written by the main loop. */
static volatile uint32_t s_dropped;
static volatile uint32_t s_high_water;
static uint32_t s_sequence; /* Interrupt only. */

void sample_queue_init(void)
{
    s_head = 0U;
    s_tail = 0U;
    s_dropped = 0U;
    s_high_water = 0U;
    s_sequence = 0U;
}

bool sample_queue_push(const uint16_t *samples, uint32_t t_ms)
{
    const uint32_t head = s_head;
    const uint32_t used = head - s_tail;
    sample_block_t *block;

    if (samples == NULL) {
        return false;
    }
    s_sequence++;
    if (used >= SAMPLE_QUEUE_BLOCKS) {
        s_dropped++;
        return false;
    }

    block = &s_blocks[head & INDEX_MASK];
    block->sequence = s_sequence;
    block->t_ms = t_ms;
    (void)memcpy(block->frame, samples, sizeof(block->frame));

    /* The data must be complete before the consumer can see the new head. */
    atomic_signal_fence(memory_order_release);
    s_head = head + 1U;
    if ((used + 1U) > s_high_water) {
        s_high_water = used + 1U;
    }
    return true;
}

bool sample_queue_pop(sample_block_t *block)
{
    const uint32_t tail = s_tail;

    if ((block == NULL) || (tail == s_head)) {
        return false;
    }
    atomic_signal_fence(memory_order_acquire);
    *block = s_blocks[tail & INDEX_MASK];
    atomic_signal_fence(memory_order_release);
    s_tail = tail + 1U;
    return true;
}

uint32_t sample_queue_dropped(void)
{
    return s_dropped;
}

uint32_t sample_queue_high_water(void)
{
    return s_high_water;
}
