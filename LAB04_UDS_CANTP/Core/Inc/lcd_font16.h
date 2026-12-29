/**
 * @file  lcd_font16.h
 * @brief Fixed-width font, 11 x 16 pixels, ASCII 32..126 and a filled box.
 */
#ifndef LCD_FONT16_H
#define LCD_FONT16_H

#include <stdint.h>

#define LCD_FONT16_WIDTH      (11U)
#define LCD_FONT16_HEIGHT     (16U)
#define LCD_FONT16_ROW_BYTES  (2U) /**< Bit 15 of the big-endian row is the left pixel. */
#define LCD_FONT16_GLYPH_SIZE (LCD_FONT16_HEIGHT * LCD_FONT16_ROW_BYTES)

/**
 * @brief Bitmap of a character, LCD_FONT16_GLYPH_SIZE bytes from top to bottom.
 *
 * @param c ASCII 32..126, or 127 for a filled box. Others look like '?'.
 */
const uint8_t *lcd_font16_glyph(char c);

#endif /* LCD_FONT16_H */
