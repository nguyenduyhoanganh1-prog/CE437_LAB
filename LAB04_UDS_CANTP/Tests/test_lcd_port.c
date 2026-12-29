/**
 * @file  test_lcd_port.c
 * @brief Host tests of lcd_port.c against a fake HAL.
 *
 * NOT part of the firmware build. Run with: sh Tests/run_tests.sh
 */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "lcd_port.h"
#include "spi.h"

#define SENT_MAX (64U)

typedef struct {
    uint8_t byte;
    bool data; /* Level of DC. */
} sent_t;

SPI_HandleTypeDef hspi1;
GPIO_TypeDef fake_gpiob;

static struct {
    uint16_t pins; /* Output levels. */
    sent_t sent[SENT_MAX];
    uint32_t sent_count;
    bool cs_was_high; /* CS must be low for every byte. */
    HAL_StatusTypeDef transmit_result;
    uint32_t fail_after; /* Good transmit calls before transmit_result applies. */
    HAL_StatusTypeDef dma_result;
    const uint8_t *dma_data;
    uint16_t dma_size;
    uint32_t aborts;
} hal;

static bool pin(uint16_t mask) { return (hal.pins & mask) != 0U; }

void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t mask, GPIO_PinState state)
{
    CHECK(port == &fake_gpiob);
    hal.pins = (uint16_t)((state == GPIO_PIN_SET) ? (hal.pins | mask) : (hal.pins & ~mask));
}

HAL_StatusTypeDef HAL_SPI_Transmit(SPI_HandleTypeDef *hspi, const uint8_t *data, uint16_t size,
                                   uint32_t timeout)
{
    CHECK(hspi == &hspi1);
    CHECK((timeout > 0U) && (timeout <= 5U));
    hal.cs_was_high = hal.cs_was_high || pin(LCD_CS_Pin);
    if (hal.fail_after > 0U) {
        hal.fail_after--;
    } else if (hal.transmit_result != HAL_OK) {
        return hal.transmit_result;
    }
    for (uint16_t i = 0U; i < size; i++) {
        hal.sent[hal.sent_count % SENT_MAX] = (sent_t){data[i], pin(LCD_DC_Pin)};
        hal.sent_count++;
    }
    return HAL_OK;
}

HAL_StatusTypeDef HAL_SPI_Transmit_DMA(SPI_HandleTypeDef *hspi, const uint8_t *data, uint16_t size)
{
    CHECK(!pin(LCD_CS_Pin));
    CHECK(pin(LCD_DC_Pin));
    if (hal.dma_result != HAL_OK) {
        return hal.dma_result;
    }
    hal.dma_data = data;
    hal.dma_size = size;
    hspi->state = HAL_SPI_STATE_BUSY_TX;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_SPI_Abort(SPI_HandleTypeDef *hspi)
{
    hal.aborts++;
    hspi->state = HAL_SPI_STATE_READY;
    return HAL_OK;
}

HAL_SPI_StateTypeDef HAL_SPI_GetState(const SPI_HandleTypeDef *hspi) { return hspi->state; }
uint32_t HAL_SPI_GetError(const SPI_HandleTypeDef *hspi) { return hspi->error; }

static void setup(void)
{
    memset(&hal, 0, sizeof(hal));
    hspi1 = (SPI_HandleTypeDef){.state = HAL_SPI_STATE_READY};
    hal.pins = LCD_BL_Pin;
    lcd_port_init();
}

static void test_init_sets_idle_levels(void)
{
    setup();
    CHECK(pin(LCD_CS_Pin));
    CHECK(pin(T_CS_Pin)); /* Touch controller on the same bus, never selected. */
    CHECK(pin(LCD_RST_Pin));
    CHECK(!pin(LCD_BL_Pin));
    CHECK(lcd_port_poll(0U) == LCD_PORT_IDLE);

    lcd_port_set_backlight(true);
    CHECK(pin(LCD_BL_Pin));
    lcd_port_set_reset(true);
    CHECK(!pin(LCD_RST_Pin)); /* Active low. */
    lcd_port_set_reset(false);
    CHECK(pin(LCD_RST_Pin));
}

static void test_command_then_data(void)
{
    const uint8_t data[3] = {0x11, 0x22, 0x33};

    setup();
    CHECK(lcd_port_write(0x2AU, data, sizeof(data)) == APP_OK);
    CHECK(hal.sent_count == 4U);
    CHECK((hal.sent[0].byte == 0x2AU) && !hal.sent[0].data);
    CHECK((hal.sent[1].byte == 0x11U) && hal.sent[1].data);
    CHECK((hal.sent[3].byte == 0x33U) && hal.sent[3].data);
    CHECK(!hal.cs_was_high);
    CHECK(pin(LCD_CS_Pin));

    setup();
    CHECK(lcd_port_write(0x29U, NULL, 0U) == APP_OK);
    CHECK(hal.sent_count == 1U);
}

static void test_write_errors(void)
{
    const uint8_t data[1] = {0x11};

    setup();
    CHECK(lcd_port_write(0x2AU, NULL, 1U) == APP_ERR_PARAM);
    CHECK(lcd_port_write(0x2AU, data, LCD_PORT_WRITE_MAX + 1U) == APP_ERR_PARAM);
    CHECK(hal.sent_count == 0U);

    hal.transmit_result = HAL_ERROR;
    CHECK(lcd_port_write(0x2AU, data, 1U) == APP_ERR_HAL);
    CHECK(pin(LCD_CS_Pin));
    hal.fail_after = 1U; /* The command passes, the data does not. */
    CHECK(lcd_port_write(0x2AU, data, 1U) == APP_ERR_HAL);
    CHECK(pin(LCD_CS_Pin));
}

static void test_pixels_by_dma(void)
{
    static const uint8_t pixels[16] = {0};

    setup();
    CHECK(lcd_port_send_pixels(pixels, sizeof(pixels), 1000U) == APP_OK);
    CHECK((hal.dma_data == pixels) && (hal.dma_size == sizeof(pixels)));
    CHECK(lcd_port_poll(1000U) == LCD_PORT_BUSY);
    CHECK(!pin(LCD_CS_Pin)); /* Selected until the last bit is out. */
    CHECK(lcd_port_write(0x2AU, NULL, 0U) == APP_ERR_BUSY);
    CHECK(lcd_port_send_pixels(pixels, sizeof(pixels), 1000U) == APP_ERR_BUSY);
    CHECK(!pin(LCD_CS_Pin));

    hspi1.state = HAL_SPI_STATE_READY;
    CHECK(lcd_port_poll(1001U) == LCD_PORT_IDLE);
    CHECK(pin(LCD_CS_Pin));
    CHECK(lcd_port_write(0x2AU, NULL, 0U) == APP_OK);
}

static void test_pixel_errors(void)
{
    static const uint8_t pixels[16] = {0};

    setup();
    CHECK(lcd_port_send_pixels(NULL, 1U, 0U) == APP_ERR_PARAM);
    CHECK(lcd_port_send_pixels(pixels, 0U, 0U) == APP_ERR_PARAM);
    CHECK(lcd_port_send_pixels(pixels, 65536U, 0U) == APP_ERR_PARAM);
    hal.dma_result = HAL_ERROR;
    CHECK(lcd_port_send_pixels(pixels, sizeof(pixels), 0U) == APP_ERR_HAL);
    CHECK(pin(LCD_CS_Pin));
    CHECK(lcd_port_poll(0U) == LCD_PORT_IDLE);

    /* A transfer that ends with an error. */
    setup();
    CHECK(lcd_port_send_pixels(pixels, sizeof(pixels), 0U) == APP_OK);
    hspi1.state = HAL_SPI_STATE_READY;
    hspi1.error = HAL_SPI_ERROR_DMA;
    CHECK(lcd_port_poll(1U) == LCD_PORT_FAILED);
    CHECK(pin(LCD_CS_Pin));
    CHECK(lcd_port_poll(2U) == LCD_PORT_IDLE); /* Reported once. */
}

static void test_stuck_transfer_is_aborted(void)
{
    static const uint8_t pixels[16] = {0};
    const uint32_t start = UINT32_MAX - 2U; /* Across the overflow of the tick. */

    setup();
    CHECK(lcd_port_send_pixels(pixels, sizeof(pixels), start) == APP_OK);
    CHECK(lcd_port_poll(start + LCD_PORT_DMA_TIMEOUT_MS - 1U) == LCD_PORT_BUSY);
    CHECK(hal.aborts == 0U);
    CHECK(lcd_port_poll(start + LCD_PORT_DMA_TIMEOUT_MS) == LCD_PORT_FAILED);
    CHECK(hal.aborts == 1U);
    CHECK(pin(LCD_CS_Pin));
}

int main(void)
{
    test_init_sets_idle_levels();
    test_command_then_data();
    test_write_errors();
    test_pixels_by_dma();
    test_pixel_errors();
    test_stuck_transfer_is_aborted();
    return check_report();
}
