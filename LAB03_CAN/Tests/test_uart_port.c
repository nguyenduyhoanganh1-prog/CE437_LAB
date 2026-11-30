/**
 * @file  test_uart_port.c
 * @brief Host (PC) unit tests for uart_port with a fake HAL.
 *
 * This file is NOT part of the firmware build. Run from the project root:
 *
 *   gcc -std=c11 -Wall -Wextra -Werror -ITests/fakes -ICore/Inc Tests/test_uart_port.c Core/Src/uart_port.c -o Tests/test_uart_port.exe
 *   Tests/test_uart_port.exe
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "uart_port.h"
#include "usart.h"

static uint32_t s_checks;
static uint32_t s_failures;

#define CHECK(cond)                                                     \
    do {                                                                \
        s_checks++;                                                     \
        if (!(cond)) {                                                  \
            s_failures++;                                               \
            printf("  FAIL %s:%d  %s\n", __func__, __LINE__, #cond);    \
        }                                                               \
    } while (0)

#define WIRE_SIZE (16384U)

UART_HandleTypeDef huart1;

static struct {
    char wire[WIRE_SIZE]; /* Everything that left the MCU. */
    uint32_t wire_len;
    const uint8_t *dma_data;
    uint16_t dma_size;
    uint32_t dma_starts;
    HAL_StatusTypeDef tx_result;
    uint8_t *rx_target;
    uint32_t rx_arms;
    HAL_StatusTypeDef rx_result;
    uint32_t primask;
    bool unmasked_start;
    bool in_isr;
} fake;

HAL_StatusTypeDef HAL_UART_Transmit_DMA(UART_HandleTypeDef *huart, const uint8_t *data,
                                        uint16_t size)
{
    CHECK(size > 0U);
    CHECK(huart->gState == HAL_UART_STATE_READY);
    fake.unmasked_start = fake.unmasked_start || ((fake.primask == 0U) && !fake.in_isr);
    if (fake.tx_result != HAL_OK) {
        return fake.tx_result;
    }
    huart->gState = HAL_UART_STATE_BUSY_TX;
    fake.dma_data = data;
    fake.dma_size = size;
    fake.dma_starts++;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *huart, uint8_t *data, uint16_t size)
{
    (void)huart;
    CHECK(size == 1U);
    fake.rx_target = data;
    fake.rx_arms++;
    return fake.rx_result;
}

uint32_t __get_PRIMASK(void) { return fake.primask; }
void __set_PRIMASK(uint32_t value) { fake.primask = value; }
void __disable_irq(void) { fake.primask = 1U; }

static void setup(void)
{
    memset(&fake, 0, sizeof(fake));
    huart1.gState = HAL_UART_STATE_READY;
    huart1.ErrorCode = 0U;
    CHECK(uart_port_init() == APP_OK);
}

/* Finish the running DMA transfer, as the hardware would. */
static void complete_dma(void)
{
    memcpy(&fake.wire[fake.wire_len], fake.dma_data, fake.dma_size);
    fake.wire_len += fake.dma_size;
    huart1.gState = HAL_UART_STATE_READY;
    fake.in_isr = true;
    HAL_UART_TxCpltCallback(&huart1);
    fake.in_isr = false;
}

static void complete_all(void)
{
    while (huart1.gState == HAL_UART_STATE_BUSY_TX) {
        complete_dma();
    }
}

static void receive(uint8_t byte)
{
    *fake.rx_target = byte;
    HAL_UART_RxCpltCallback(&huart1);
}

static void test_write_is_sent_by_dma(void)
{
    setup();
    CHECK(uart_port_write("hello", 5U) == APP_OK);
    CHECK(fake.dma_starts == 1U);
    complete_all();
    CHECK((fake.wire_len == 5U) && (memcmp(fake.wire, "hello", 5U) == 0));
    CHECK(!fake.unmasked_start);
    CHECK(fake.primask == 0U);
}

static void test_writes_during_dma_are_chained_in_order(void)
{
    setup();
    CHECK(uart_port_write("one", 3U) == APP_OK);
    CHECK(uart_port_write("two", 3U) == APP_OK);
    CHECK(uart_port_write("three", 5U) == APP_OK);
    CHECK(fake.dma_starts == 1U);
    complete_all();
    CHECK(fake.dma_starts == 2U); /* The waiting text goes out in one transfer. */
    CHECK((fake.wire_len == 11U) && (memcmp(fake.wire, "onetwothree", 11U) == 0));
}

static void test_full_buffer_is_all_or_nothing(void)
{
    static char big[UART_PORT_TX_SIZE];

    setup();
    memset(big, 'x', sizeof(big));
    CHECK(uart_port_write(big, sizeof(big)) == APP_OK);
    CHECK(uart_port_write("y", 1U) == APP_ERR_FULL);
    complete_all();
    CHECK(fake.wire_len == UART_PORT_TX_SIZE);
    CHECK(uart_port_write("y", 1U) == APP_OK);
    complete_all();
    CHECK(fake.wire_len == (UART_PORT_TX_SIZE + 1U));
}

static void test_ring_wrap_keeps_every_byte(void)
{
    static char expected[WIRE_SIZE];
    uint32_t total = 0U;
    char line[100];

    setup();
    for (uint32_t i = 0U; i < 100U; i++) { /* About 9.7 KB through a 2 KB ring. */
        memset(line, (int)('A' + (i % 26U)), 97U);
        CHECK(uart_port_write(line, 97U) == APP_OK);
        memcpy(&expected[total], line, 97U);
        total += 97U;
        if ((i % 3U) == 2U) {
            complete_all();
        }
    }
    complete_all();
    CHECK(fake.wire_len == total);
    CHECK(memcmp(fake.wire, expected, total) == 0);
}

static void test_index_wrap_after_64_kb(void)
{
    setup();
    for (uint32_t i = 0U; i < 1400U; i++) { /* 16-bit indices wrap twice. */
        fake.wire_len = 0U;
        CHECK(uart_port_write("0123456789abcdef0123456789abcdef0123456789abcdef"
                              "0123456789abcdef0123456789abcdef0123456789abcd", 94U) == APP_OK);
        complete_all();
        CHECK(fake.wire_len == 94U);
    }
}

static void test_failed_start_is_retried(void)
{
    setup();
    fake.tx_result = HAL_BUSY;
    CHECK(uart_port_write("abc", 3U) == APP_OK);
    uart_port_poll();
    CHECK(fake.dma_starts == 0U);
    fake.tx_result = HAL_OK;
    uart_port_poll();
    complete_all();
    CHECK((fake.wire_len == 3U) && (memcmp(fake.wire, "abc", 3U) == 0));
    uart_port_poll(); /* Nothing left: must not start an empty transfer. */
    CHECK(fake.dma_starts == 1U);
}

static void test_dma_error_does_not_stall_transmission(void)
{
    uart_port_stats_t stats;

    setup();
    CHECK(uart_port_write("lost", 4U) == APP_OK);
    CHECK(uart_port_write("next", 4U) == APP_OK);
    huart1.gState = HAL_UART_STATE_READY; /* HAL ends the transfer on error. */
    huart1.ErrorCode = HAL_UART_ERROR_DMA;
    fake.in_isr = true;
    HAL_UART_ErrorCallback(&huart1);
    fake.in_isr = false;
    complete_all();
    CHECK((fake.wire_len == 4U) && (memcmp(fake.wire, "next", 4U) == 0));
    CHECK(uart_port_get_stats(&stats) == APP_OK);
    CHECK((stats.tx_errors == 1U) && (stats.rx_errors == 0U));
}

static void test_receive_order_and_overflow(void)
{
    uart_port_stats_t stats;
    uint8_t byte = 0U;

    setup();
    CHECK(uart_port_read(&byte) == APP_ERR_EMPTY);
    for (uint32_t i = 0U; i < (UART_PORT_RX_SIZE + 5U); i++) {
        receive((uint8_t)i);
    }
    for (uint32_t i = 0U; i < UART_PORT_RX_SIZE; i++) {
        CHECK(uart_port_read(&byte) == APP_OK);
        CHECK(byte == (uint8_t)i);
    }
    CHECK(uart_port_read(&byte) == APP_ERR_EMPTY);
    CHECK(uart_port_get_stats(&stats) == APP_OK);
    CHECK(stats.rx_dropped == 5U);
}

static void test_receive_index_wrap(void)
{
    uint8_t byte = 0U;

    setup();
    for (uint32_t i = 0U; i < 1000U; i++) {
        receive((uint8_t)(i * 7U));
        CHECK(uart_port_read(&byte) == APP_OK);
        CHECK(byte == (uint8_t)(i * 7U));
    }
}

static void test_reception_is_rearmed_after_bytes_and_errors(void)
{
    uart_port_stats_t stats;

    setup();
    CHECK(fake.rx_arms == 1U);
    receive('a');
    CHECK(fake.rx_arms == 2U);
    huart1.ErrorCode = HAL_UART_ERROR_ORE;
    HAL_UART_ErrorCallback(&huart1);
    CHECK(fake.rx_arms == 3U);
    CHECK(uart_port_get_stats(&stats) == APP_OK);
    CHECK((stats.rx_errors == 1U) && (stats.tx_errors == 0U));
}

static void test_stale_dma_flag_is_not_counted_again(void)
{
    uart_port_stats_t stats;

    setup(); /* TX idle, but the HAL may still hold an old DMA error bit. */
    huart1.ErrorCode = HAL_UART_ERROR_DMA | HAL_UART_ERROR_NE;
    HAL_UART_ErrorCallback(&huart1);
    CHECK(uart_port_get_stats(&stats) == APP_OK);
    CHECK((stats.tx_errors == 0U) && (stats.rx_errors == 1U));
}

static void test_rx_error_does_not_disturb_transmission(void)
{
    setup();
    CHECK(uart_port_write("abc", 3U) == APP_OK);
    huart1.ErrorCode = HAL_UART_ERROR_NE;
    HAL_UART_ErrorCallback(&huart1);
    complete_all();
    CHECK((fake.wire_len == 3U) && (fake.dma_starts == 1U));
}

static void test_bad_arguments_and_foreign_handle(void)
{
    UART_HandleTypeDef other = {.gState = HAL_UART_STATE_READY};
    uint32_t arms;

    setup();
    arms = fake.rx_arms;
    CHECK(uart_port_write(NULL, 1U) == APP_ERR_PARAM);
    CHECK(uart_port_write("", 0U) == APP_ERR_PARAM);
    CHECK(uart_port_write("x", UART_PORT_TX_SIZE + 1U) == APP_ERR_PARAM);
    CHECK(uart_port_read(NULL) == APP_ERR_PARAM);
    CHECK(uart_port_get_stats(NULL) == APP_ERR_PARAM);
    HAL_UART_TxCpltCallback(&other);
    HAL_UART_RxCpltCallback(&other);
    HAL_UART_ErrorCallback(&other);
    CHECK(fake.rx_arms == arms);

    memset(&fake, 0, sizeof(fake));
    fake.rx_result = HAL_ERROR;
    CHECK(uart_port_init() == APP_ERR_HAL);
}

int main(void)
{
    test_write_is_sent_by_dma();
    test_writes_during_dma_are_chained_in_order();
    test_full_buffer_is_all_or_nothing();
    test_ring_wrap_keeps_every_byte();
    test_index_wrap_after_64_kb();
    test_failed_start_is_retried();
    test_dma_error_does_not_stall_transmission();
    test_receive_order_and_overflow();
    test_receive_index_wrap();
    test_reception_is_rearmed_after_bytes_and_errors();
    test_stale_dma_flag_is_not_counted_again();
    test_rx_error_does_not_disturb_transmission();
    test_bad_arguments_and_foreign_handle();

    printf("%lu checks, %lu failures\n", (unsigned long)s_checks, (unsigned long)s_failures);
    return (s_failures == 0U) ? 0 : 1;
}
