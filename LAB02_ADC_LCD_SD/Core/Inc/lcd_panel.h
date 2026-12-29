/**
 * @file  lcd_panel.h
 * @brief Waveshare 2.8inch Resistive Touch LCD, 320 x 240, landscape, RGB565.
 *
 * Waveshare sells this module with one of two controllers that do not
 * understand each other's commands; select yours in lcd_config.h. The start-up
 * needs some waiting, which is done in small steps so that the ADC processing keeps running.
 */
#ifndef LCD_PANEL_H
#define LCD_PANEL_H

#include <stddef.h>
#include <stdint.h>

#include "app_error.h"

#define LCD_PANEL_WIDTH  (320U)
#define LCD_PANEL_HEIGHT (240U)

typedef enum { LCD_PANEL_ST7789 = 0, LCD_PANEL_HX8347D, LCD_PANEL_TYPE_COUNT } lcd_panel_type_t;

typedef enum {
    LCD_PANEL_STARTING = 0,
    LCD_PANEL_READY,  /**< lcd_panel_draw() may be called. */
    LCD_PANEL_BUSY,   /**< Pixels are being sent. */
    LCD_PANEL_FAILED  /**< SPI error; stays until the next lcd_panel_init(). */
} lcd_panel_state_t;

typedef struct {
    uint16_t x;
    uint16_t y;
    uint16_t width;
    uint16_t height;
} lcd_area_t;

/**
 * @brief Reset the panel and begin the start-up sequence.
 *
 * @return APP_OK or APP_ERR_PARAM.
 */
app_error_t lcd_panel_init(lcd_panel_type_t type, uint32_t now_ms);

/** @brief Do the next step of the start-up or check the transfer. Never waits. */
lcd_panel_state_t lcd_panel_process(uint32_t now_ms);

/**
 * @brief Start to fill an area, row by row from the top left.
 *
 * @param pixels Two bytes per pixel, high byte first; must stay unchanged until
 *               lcd_panel_process() is no longer BUSY.
 * @return APP_OK, APP_ERR_PARAM (outside the panel), APP_ERR_STATE (not ready)
 *         or APP_ERR_HAL.
 */
app_error_t lcd_panel_draw(const lcd_area_t *area, const uint8_t *pixels, uint32_t now_ms);

/** @brief "ST7789" or "HX8347D". */
const char *lcd_panel_type_text(lcd_panel_type_t type);

#endif /* LCD_PANEL_H */
