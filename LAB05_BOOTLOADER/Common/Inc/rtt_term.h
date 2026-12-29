/**
 * @file  rtt_term.h
 * @brief Terminal over the debug probe (SEGGER RTT layout). Pure logic.
 *
 * A stand-in for the UART when no USB-UART adapter works: the firmware keeps
 * two ring buffers in RAM, and OpenOCD reads and writes them through the
 * ST-Link while the CPU keeps running. Nothing here waits: a line that does
 * not fit is dropped and counted.
 *
 * The layout of rtt_term_block_t is the one SEGGER RTT defines, so that
 * OpenOCD ("rtt setup ... \"SEGGER RTT\"") finds and understands it.
 */
#ifndef RTT_TERM_H
#define RTT_TERM_H

#include <stddef.h>
#include <stdint.h>

#include "app_error.h"

#define RTT_TERM_UP_SIZE   (4096U) /* Log to the PC; one WRITE logs about 1 KB. */
#define RTT_TERM_DOWN_SIZE (64U)   /* Commands from the PC. */
#define RTT_TERM_ID_SIZE   (16U)

/** One ring buffer, exactly as SEGGER RTT lays it out. */
typedef struct {
    const char *name;
    uint8_t *buffer;
    uint32_t size;
    volatile uint32_t write_offset; /**< Up: written by the firmware. Down: by the PC. */
    volatile uint32_t read_offset;  /**< Up: written by the PC. Down: by the firmware. */
    uint32_t flags;                 /**< 0: drop data that does not fit. */
} rtt_term_buffer_t;

/** The control block OpenOCD looks for in RAM. */
typedef struct {
    char id[RTT_TERM_ID_SIZE]; /**< "SEGGER RTT", written last by rtt_term_init(). */
    int32_t up_count;
    int32_t down_count;
    rtt_term_buffer_t up;
    rtt_term_buffer_t down;
} rtt_term_block_t;

/**
 * @brief Publish the control block. Call once at start-up.
 *
 * Boot manager and application keep the block at the same address (linker section
 * .rtt_term). If a correct one is already there, it stays, so the last lines of
 * the boot manager still reach the PC after the jump.
 */
void rtt_term_init(void);

/**
 * @brief Queue text for the PC. Never blocks; all or nothing.
 *
 * @return APP_OK, APP_ERR_FULL (nothing stored, counted), APP_ERR_STATE (not
 *         initialised) or APP_ERR_PARAM.
 */
app_error_t rtt_term_write(const char *text, size_t length);

/**
 * @brief Take one byte typed on the PC.
 *
 * @return APP_OK, APP_ERR_EMPTY or APP_ERR_PARAM.
 */
app_error_t rtt_term_read(uint8_t *byte);

/** @brief Writes refused since rtt_term_init(), because the PC did not read fast enough. */
uint32_t rtt_term_dropped(void);

/** @brief The control block, so the host tests can play the part of the PC. */
rtt_term_block_t *rtt_term_block(void);

#endif /* RTT_TERM_H */
