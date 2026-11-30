/**
 * @file  frame_queue.c
 * @brief Lock-free single-producer single-consumer CAN frame queue.
 *
 * head and tail run freely from 0 to 255 and are masked only when indexing, so
 * (head - tail) is always the fill level and all slots can be used. Each index
 * has one writer, so no interrupt masking is needed on a single-core MCU.
 */
#include "frame_queue.h"

#include <stdatomic.h>
#include <stddef.h>

#define INDEX_MASK (FRAME_QUEUE_CAPACITY - 1U)

_Static_assert((FRAME_QUEUE_CAPACITY & INDEX_MASK) == 0U, "capacity must be a power of two");
_Static_assert(FRAME_QUEUE_CAPACITY <= 128U, "capacity must fit 8-bit free-running indices");

app_error_t frame_queue_init(frame_queue_t *queue)
{
    if (queue == NULL) {
        return APP_ERR_PARAM;
    }

    queue->head = 0U;
    queue->tail = 0U;
    return APP_OK;
}

app_error_t frame_queue_push(frame_queue_t *queue, const can_frame_t *frame)
{
    uint8_t head;

    if ((queue == NULL) || (frame == NULL)) {
        return APP_ERR_PARAM;
    }

    head = queue->head;
    if ((uint8_t)(head - queue->tail) >= FRAME_QUEUE_CAPACITY) {
        return APP_ERR_FULL;
    }

    queue->slots[head & INDEX_MASK] = *frame;
    /* The slot must be written before the consumer can see the new head. */
    atomic_signal_fence(memory_order_release);
    queue->head = (uint8_t)(head + 1U);
    return APP_OK;
}

app_error_t frame_queue_pop(frame_queue_t *queue, can_frame_t *frame)
{
    uint8_t tail;

    if ((queue == NULL) || (frame == NULL)) {
        return APP_ERR_PARAM;
    }

    tail = queue->tail;
    if (tail == queue->head) {
        return APP_ERR_EMPTY;
    }

    atomic_signal_fence(memory_order_acquire);
    *frame = queue->slots[tail & INDEX_MASK];
    /* The slot must be read before the producer may reuse it. */
    atomic_signal_fence(memory_order_release);
    queue->tail = (uint8_t)(tail + 1U);
    return APP_OK;
}
