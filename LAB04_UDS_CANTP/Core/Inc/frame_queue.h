/**
 * @file  frame_queue.h
 * @brief Fixed-size CAN frame queue: one producer (ISR), one consumer (main loop).
 */
#ifndef FRAME_QUEUE_H
#define FRAME_QUEUE_H

#include <stdint.h>

#include "app_error.h"
#include "can_frame.h"

/* Power of two. Diagnostics runs one request at a time, so 16 is plenty. */
#define FRAME_QUEUE_CAPACITY (16U)

/** Do not access the fields directly. */
typedef struct {
    can_frame_t slots[FRAME_QUEUE_CAPACITY];
    volatile uint8_t head; /**< Free-running, written by the producer only. */
    volatile uint8_t tail; /**< Free-running, written by the consumer only. */
} frame_queue_t;

/**
 * @brief Empty the queue. Call only while the producer is inactive.
 *
 * @return APP_OK, or APP_ERR_PARAM on a NULL pointer.
 */
app_error_t frame_queue_init(frame_queue_t *queue);

/**
 * @brief Append a frame (producer side, ISR safe).
 *
 * @return APP_OK, APP_ERR_FULL (frame not stored) or APP_ERR_PARAM.
 */
app_error_t frame_queue_push(frame_queue_t *queue, const can_frame_t *frame);

/**
 * @brief Remove the oldest frame (consumer side).
 *
 * @return APP_OK, APP_ERR_EMPTY (output untouched) or APP_ERR_PARAM.
 */
app_error_t frame_queue_pop(frame_queue_t *queue, can_frame_t *frame);

#endif /* FRAME_QUEUE_H */
