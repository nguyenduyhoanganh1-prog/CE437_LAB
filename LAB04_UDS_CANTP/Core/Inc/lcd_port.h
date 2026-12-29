/**
 * @file  lcd_port.h
 * @brief SPI1 and control lines of the LCD. The only module that calls the HAL
 *        for the display.
 *
 * Commands are a few bytes and sent directly (some microseconds). Pixels are
 * sent by DMA, so the main loop goes on meanwhile. Main loop only, never call
 * this from an interrupt.
 */
#ifndef LCD_PORT_H
#define LCD_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_error.h"

#define LCD_PORT_WRITE_MAX      (16U) /**< Data bytes of one command. */
#define LCD_PORT_DMA_TIMEOUT_MS (20U) /**< One character takes about 0.3 ms. */

typedef enum {
    LCD_PORT_IDLE = 0,
    LCD_PORT_BUSY,  /**< Pixels are being sent. */
    LCD_PORT_FAILED /**< The last pixel transfer failed; reported once. */
} lcd_port_state_t;

/** @brief Deselect LCD and touch controller, backlight off, reset released. */
void lcd_port_init(void);

/** @brief Drive the reset line (active low on the wire). */
void lcd_port_set_reset(bool active);

/** @brief Switch the backlight. */
void lcd_port_set_backlight(bool on);

/**
 * @brief Send one command byte and its data bytes.
 *
 * @param data May be NULL if @p length is 0.
 * @return APP_OK, APP_ERR_PARAM, APP_ERR_BUSY (pixels being sent) or APP_ERR_HAL.
 */
app_error_t lcd_port_write(uint8_t command, const uint8_t *data, size_t length);

/**
 * @brief Start sending pixels, high byte first. Returns at once.
 *
 * @param pixels Must stay unchanged until lcd_port_poll() is no longer BUSY.
 * @return APP_OK, APP_ERR_PARAM, APP_ERR_BUSY or APP_ERR_HAL.
 */
app_error_t lcd_port_send_pixels(const uint8_t *pixels, size_t length, uint32_t now_ms);

/** @brief Finish a transfer that is done, or cancel one that takes too long. */
lcd_port_state_t lcd_port_poll(uint32_t now_ms);

#endif /* LCD_PORT_H */
