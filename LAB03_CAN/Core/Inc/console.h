/**
 * @file  console.h
 * @brief UART console: executes commands and writes the log.
 *
 * Logs one RX/TX/ACK/STAT group per second, plus a line whenever something
 * changes. At most one line is built per call, so the CAN schedule is hardly
 * delayed. A line that does not fit in the UART buffer is retried, not lost.
 * Typed text is echoed, and the log pauses while a line is being typed.
 */
#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdint.h>

#include "app_error.h"

/**
 * @brief Reset the console and queue the start-up lines.
 *
 * Call after uart_port_init(), can_port_init() and app_can_init().
 *
 * @return APP_OK or APP_ERR_PARAM.
 */
app_error_t console_init(uint32_t now_ms);

/** @brief Run one non-blocking step. Call from the main loop. */
void console_process(uint32_t now_ms);

#endif /* CONSOLE_H */
