/**
 * @file  lcd_port.c
 * @brief SPI1 and control lines of the LCD.
 */
#include "lcd_port.h"

#include "spi.h"

#define WRITE_TIMEOUT_MS (2U) /* 16 bytes at 10.5 Mbit/s take 13 us. */

static bool s_sending; /* A DMA transfer was started and is not finished yet. */
static uint32_t s_since_ms;

static void select_lcd(bool on)
{
    HAL_GPIO_WritePin(LCD_CS_GPIO_Port, LCD_CS_Pin, on ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static void select_data(bool data)
{
    HAL_GPIO_WritePin(LCD_DC_GPIO_Port, LCD_DC_Pin, data ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void lcd_port_init(void)
{
    s_sending = false;
    select_lcd(false);
    /* The touch controller shares the bus and is not used in this lab. */
    HAL_GPIO_WritePin(T_CS_GPIO_Port, T_CS_Pin, GPIO_PIN_SET);
    lcd_port_set_backlight(false);
    lcd_port_set_reset(false);
}

void lcd_port_set_reset(bool active)
{
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, active ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

void lcd_port_set_backlight(bool on)
{
    HAL_GPIO_WritePin(LCD_BL_GPIO_Port, LCD_BL_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

app_error_t lcd_port_write(uint8_t command, const uint8_t *data, size_t length)
{
    HAL_StatusTypeDef status;

    if ((length > LCD_PORT_WRITE_MAX) || ((length > 0U) && (data == NULL))) {
        return APP_ERR_PARAM;
    }
    if (s_sending) {
        return APP_ERR_BUSY;
    }

    select_data(false);
    select_lcd(true);
    status = HAL_SPI_Transmit(&hspi1, &command, 1U, WRITE_TIMEOUT_MS);
    if ((status == HAL_OK) && (length > 0U)) {
        select_data(true);
        status = HAL_SPI_Transmit(&hspi1, data, (uint16_t)length, WRITE_TIMEOUT_MS);
    }
    select_lcd(false);
    return (status == HAL_OK) ? APP_OK : APP_ERR_HAL;
}

app_error_t lcd_port_send_pixels(const uint8_t *pixels, size_t length, uint32_t now_ms)
{
    if ((pixels == NULL) || (length == 0U) || (length > UINT16_MAX)) {
        return APP_ERR_PARAM;
    }
    if (s_sending) {
        return APP_ERR_BUSY;
    }

    select_data(true);
    select_lcd(true);
    if (HAL_SPI_Transmit_DMA(&hspi1, pixels, (uint16_t)length) != HAL_OK) {
        select_lcd(false);
        return APP_ERR_HAL;
    }
    s_sending = true;
    s_since_ms = now_ms;
    return APP_OK;
}

lcd_port_state_t lcd_port_poll(uint32_t now_ms)
{
    bool failed;

    if (!s_sending) {
        return LCD_PORT_IDLE;
    }
    if (HAL_SPI_GetState(&hspi1) == HAL_SPI_STATE_READY) {
        /* The HAL waits for the last bit before it reports READY. */
        failed = (HAL_SPI_GetError(&hspi1) != HAL_SPI_ERROR_NONE);
    } else if ((uint32_t)(now_ms - s_since_ms) < LCD_PORT_DMA_TIMEOUT_MS) {
        return LCD_PORT_BUSY;
    } else {
        (void)HAL_SPI_Abort(&hspi1); /* The result does not matter: it failed anyway. */
        failed = true;
    }
    s_sending = false;
    select_lcd(false);
    return failed ? LCD_PORT_FAILED : LCD_PORT_IDLE;
}
