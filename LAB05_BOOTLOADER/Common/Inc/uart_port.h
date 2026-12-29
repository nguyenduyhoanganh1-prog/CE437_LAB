/* Non-blocking USART1: buffered DMA transmit, interrupt receive.
 *
 * This is the only module that calls the HAL UART driver. The USART1 and
 * DMA2 Stream 7 interrupts must share one preemption priority (CubeMX: 4). */
#ifndef UART_PORT_H
#define UART_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_error.h"

#define UART_PORT_TX_SIZE (4096U) /* Power of two. Boot log and STATUS fit at once. */
#define UART_PORT_RX_SIZE (128U)  /* Power of two. */

typedef struct {
    uint32_t tx_errors;
    uint32_t rx_errors;
    uint32_t rx_dropped;
} uart_port_stats_t;

/* Clear the buffers and start receiving. Call after MX_USART1_UART_Init(). */
app_error_t uart_port_init(void);

/* Queue text for transmission. Never blocks; all or nothing. */
app_error_t uart_port_write(const char *text, size_t length);

/* Take one received byte. */
app_error_t uart_port_read(uint8_t *byte);

/* Retry a transfer that could not be started. Call from the main loop. */
void uart_port_poll(void);

/* True when every queued byte has left the UART. */
bool uart_port_is_idle(void);

/* Copy the statistics. */
app_error_t uart_port_get_stats(uart_port_stats_t *stats);

#endif /* UART_PORT_H */
