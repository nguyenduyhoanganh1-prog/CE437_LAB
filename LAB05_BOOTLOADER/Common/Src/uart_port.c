/**
 * @file  uart_port.c
 * @brief Non-blocking USART1: buffered DMA transmit, interrupt receive.
 *
 * Both buffers are rings with free-running indices: (head - tail) is the fill
 * level. TX: the main loop writes head, the interrupt writes tail. RX: the
 * interrupt writes head, the main loop writes tail.
 */
#include "uart_port.h"

#include <stdatomic.h>
#include <string.h>

#include "usart.h"

#define TX_MASK (UART_PORT_TX_SIZE - 1U)
#define RX_MASK (UART_PORT_RX_SIZE - 1U)

_Static_assert((UART_PORT_TX_SIZE & TX_MASK) == 0U, "TX size must be a power of two");
_Static_assert((UART_PORT_RX_SIZE & RX_MASK) == 0U, "RX size must be a power of two");
_Static_assert(UART_PORT_TX_SIZE <= 32768U, "TX size must fit 16-bit free-running indices");
_Static_assert(UART_PORT_RX_SIZE <= 128U, "RX size must fit 8-bit free-running indices");

static uint8_t s_tx[UART_PORT_TX_SIZE];
static volatile uint16_t s_tx_head;
static volatile uint16_t s_tx_tail;
static volatile uint16_t s_tx_active; /* Bytes owned by the running DMA, 0 = idle. */

static uint8_t s_rx[UART_PORT_RX_SIZE];
static volatile uint8_t s_rx_head;
static volatile uint8_t s_rx_tail;
static uint8_t s_rx_byte; /* Written by the HAL, read in its callback. */

static volatile uart_port_stats_t s_stats;

/* Start sending the next contiguous block. Call with interrupts masked, or
 * from the USART/DMA interrupts. */
static void start_next(void)
{
    uint16_t pending;
    uint16_t offset;
    uint16_t chunk;

    if (s_tx_active != 0U) {
        return;
    }
    pending = (uint16_t)(s_tx_head - s_tx_tail);
    if (pending == 0U) {
        return;
    }

    offset = (uint16_t)(s_tx_tail & TX_MASK);
    chunk = (uint16_t)(UART_PORT_TX_SIZE - offset); /* Up to the end of the array. */
    if (chunk > pending) {
        chunk = pending;
    }

    s_tx_active = chunk;
    if (HAL_UART_Transmit_DMA(&huart1, &s_tx[offset], chunk) != HAL_OK) {
        s_tx_active = 0U; /* uart_port_poll() tries again. */
    }
}

static void release_block(void)
{
    s_tx_tail = (uint16_t)(s_tx_tail + s_tx_active);
    s_tx_active = 0U;
}

app_error_t uart_port_init(void)
{
    s_tx_head = 0U;
    s_tx_tail = 0U;
    s_tx_active = 0U;
    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_stats = (uart_port_stats_t){0};

    return (HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U) == HAL_OK) ? APP_OK : APP_ERR_HAL;
}

void uart_port_poll(void)
{
    const uint32_t primask = __get_PRIMASK();

    __disable_irq();
    start_next();
    __set_PRIMASK(primask);
}

bool uart_port_is_idle(void)
{
    return (s_tx_head == s_tx_tail);
}

app_error_t uart_port_write(const char *text, size_t length)
{
    uint16_t head;
    size_t offset;
    size_t first;

    if ((text == NULL) || (length == 0U) || (length > UART_PORT_TX_SIZE)) {
        return APP_ERR_PARAM;
    }

    head = s_tx_head;
    if (length > (size_t)(UART_PORT_TX_SIZE - (uint16_t)(head - s_tx_tail))) {
        return APP_ERR_FULL;
    }

    offset = head & TX_MASK;
    first = UART_PORT_TX_SIZE - offset;
    if (first > length) {
        first = length;
    }
    (void)memcpy(&s_tx[offset], text, first);
    (void)memcpy(&s_tx[0], &text[first], length - first);

    /* The text must be in place before the interrupt can see the new head. */
    atomic_signal_fence(memory_order_release);
    s_tx_head = (uint16_t)(head + length);

    uart_port_poll();
    return APP_OK;
}

app_error_t uart_port_read(uint8_t *byte)
{
    uint8_t tail;

    if (byte == NULL) {
        return APP_ERR_PARAM;
    }

    tail = s_rx_tail;
    if (tail == s_rx_head) {
        return APP_ERR_EMPTY;
    }

    atomic_signal_fence(memory_order_acquire);
    *byte = s_rx[tail & RX_MASK];
    atomic_signal_fence(memory_order_release);
    s_rx_tail = (uint8_t)(tail + 1U);
    return APP_OK;
}

app_error_t uart_port_get_stats(uart_port_stats_t *stats)
{
    uint32_t primask;

    if (stats == NULL) {
        return APP_ERR_PARAM;
    }

    primask = __get_PRIMASK();
    __disable_irq();
    *stats = s_stats;
    __set_PRIMASK(primask);
    return APP_OK;
}

/* ---------- HAL callbacks (interrupt context) ---------- */

static void rearm_reception(void)
{
    /* HAL_BUSY is expected when reception is still running. */
    (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart != &huart1) {
        return;
    }
    release_block();
    start_next();
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    uint8_t head;

    if (huart != &huart1) {
        return;
    }

    head = s_rx_head;
    if ((uint8_t)(head - s_rx_tail) < UART_PORT_RX_SIZE) {
        s_rx[head & RX_MASK] = s_rx_byte;
        atomic_signal_fence(memory_order_release);
        s_rx_head = (uint8_t)(head + 1U);
    } else {
        s_stats.rx_dropped++;
    }
    rearm_reception();
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart != &huart1) {
        return;
    }

    /* The HAL may keep an old DMA bit, so also require a transfer it has just
     * ended. That block is lost; go on with the next one. */
    if (((huart->ErrorCode & HAL_UART_ERROR_DMA) != 0U) && (s_tx_active != 0U) &&
        (huart->gState == HAL_UART_STATE_READY)) {
        s_stats.tx_errors++;
        release_block();
        start_next();
    } else {
        s_stats.rx_errors++;
    }
    rearm_reception();
}
