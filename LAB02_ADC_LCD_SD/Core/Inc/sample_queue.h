/**
 * @file  sample_queue.h
 * @brief Single-producer / single-consumer queue of ADC blocks.
 *
 * The producer is the DMA interrupt, the consumer is the main loop. Each side
 * writes only its own index, so no interrupt has to be disabled. A block that
 * does not fit is dropped and counted; the sequence number shows the gap.
 */
#ifndef SAMPLE_QUEUE_H
#define SAMPLE_QUEUE_H

#include <stdbool.h>
#include <stdint.h>

#define SAMPLE_CHANNELS     (2U)
#define SAMPLE_BLOCK_FRAMES (8U)  /* Half of the DMA buffer. */
#define SAMPLE_QUEUE_BLOCKS (4U)  /* Power of two: 4 x 160 ms = 640 ms of reserve. */

/** Eight frames of both channels, in the order of the ADC ranks. */
typedef struct {
    uint32_t sequence; /**< Counts all blocks, including the dropped ones. */
    uint32_t t_ms;     /**< Time of the last frame. */
    uint16_t frame[SAMPLE_BLOCK_FRAMES][SAMPLE_CHANNELS];
} sample_block_t;

/** @brief Empty the queue and clear the counters. Producer must be stopped. */
void sample_queue_init(void);

/**
 * @brief Copy one finished half of the DMA buffer. Interrupt context.
 *
 * @param samples SAMPLE_BLOCK_FRAMES x SAMPLE_CHANNELS values.
 * @return false if the queue was full; the block is lost and counted.
 */
bool sample_queue_push(const uint16_t *samples, uint32_t t_ms);

/** @brief Take the oldest block. Main loop. @return false if there is none. */
bool sample_queue_pop(sample_block_t *block);

/** @brief Blocks lost because the queue was full (qdrop). */
uint32_t sample_queue_dropped(void);

/** @brief Largest number of blocks that ever waited at the same time. */
uint32_t sample_queue_high_water(void);

#endif /* SAMPLE_QUEUE_H */
