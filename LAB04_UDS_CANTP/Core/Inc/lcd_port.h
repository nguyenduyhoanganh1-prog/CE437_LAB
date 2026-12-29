/* SPI1 and control lines of the LCD. The only module that calls the HAL
 *        for the display.
 *
 * Commands are a few bytes and sent directly (some microseconds). Pixels are
 * sent by DMA, so the main loop goes on meanwhile. Main loop only, never call
 * this from an interrupt. */
#ifndef LCD_PORT_H
#define LCD_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_error.h"

#define LCD_PORT_WRITE_MAX      (16U)
#define LCD_PORT_DMA_TIMEOUT_MS (20U)

typedef enum {
    LCD_PORT_IDLE = 0,
    LCD_PORT_BUSY,
    LCD_PORT_FAILED
} lcd_port_state_t;

/* Deselect LCD and touch controller, backlight off, reset released. */
void lcd_port_init(void);

/* Drive the reset line (active low on the wire). */
void lcd_port_set_reset(bool active);

/* Switch the backlight. */
void lcd_port_set_backlight(bool on);

/* Send one command byte and its data bytes. */
app_error_t lcd_port_write(uint8_t command, const uint8_t *data, size_t length);

/* Start sending pixels, high byte first. Returns at once. */
app_error_t lcd_port_send_pixels(const uint8_t *pixels, size_t length, uint32_t now_ms);

/* Finish a transfer that is done, or cancel one that takes too long. */
lcd_port_state_t lcd_port_poll(uint32_t now_ms);

#endif /* LCD_PORT_H */
