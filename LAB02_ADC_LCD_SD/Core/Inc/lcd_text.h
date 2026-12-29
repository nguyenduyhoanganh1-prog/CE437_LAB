/**
 * @file  lcd_text.h
 * @brief Text screen of 28 x 15 characters on the LCD.
 *
 * Writing only changes a copy in RAM. lcd_text_process() then draws the changed
 * characters, at most one per call, so it never holds up the main loop.
 */
#ifndef LCD_TEXT_H
#define LCD_TEXT_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "lcd_panel.h"

#define LCD_TEXT_COLUMNS (28U)
#define LCD_TEXT_ROWS    (15U)
#define LCD_TEXT_BLOCK   ('\x7F') /**< Filled box, for a progress bar. */

typedef enum {
    LCD_TEXT_NORMAL = 0, /**< White. */
    LCD_TEXT_TITLE,      /**< Cyan. */
    LCD_TEXT_DIM,        /**< Grey. */
    LCD_TEXT_GOOD,       /**< Green. */
    LCD_TEXT_WARNING,    /**< Yellow. */
    LCD_TEXT_BAD,        /**< Red. */
    LCD_TEXT_STYLE_COUNT
} lcd_text_style_t;

/** @brief Empty screen. The panel must be started with lcd_panel_init(). */
void lcd_text_init(void);

/**
 * @brief Replace one row. What does not fit is cut off, the rest is blank.
 *
 * @return APP_OK or APP_ERR_PARAM.
 */
app_error_t lcd_text_set_row(uint32_t row, lcd_text_style_t style, const char *text);

/**
 * @brief Draw the next changed character if the panel is ready.
 *
 * @return The state of the panel, see lcd_panel_process().
 */
lcd_panel_state_t lcd_text_process(uint32_t now_ms);

/** @brief True when the panel shows everything that was written. */
bool lcd_text_is_drawn(void);

#endif /* LCD_TEXT_H */
