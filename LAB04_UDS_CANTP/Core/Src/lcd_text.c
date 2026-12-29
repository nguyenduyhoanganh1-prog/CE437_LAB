/**
 * @file  lcd_text.c
 * @brief Text screen of 28 x 15 characters on the LCD.
 */
#include "lcd_text.h"

#include <stddef.h>
#include <string.h>

#include "lcd_font16.h"

#define LEFT_MARGIN ((LCD_PANEL_WIDTH - (LCD_TEXT_COLUMNS * LCD_FONT16_WIDTH)) / 2U)

/* The panel memory holds garbage after power-on, so it is cleared in blocks. */
#define BLOCK_WIDTH      (16U)
#define BLOCK_HEIGHT     (10U)
#define BLOCKS_PER_ROW   (LCD_PANEL_WIDTH / BLOCK_WIDTH)
#define BLOCK_COUNT      (BLOCKS_PER_ROW * (LCD_PANEL_HEIGHT / BLOCK_HEIGHT))

#define BYTES_PER_PIXEL (2U)
#define CELL_PIXELS     (LCD_FONT16_WIDTH * LCD_FONT16_HEIGHT)
#define ROW_LEFT_BIT    (0x8000U)
#define BITS_PER_BYTE   (8U)
#define ALL_COLUMNS     ((1UL << LCD_TEXT_COLUMNS) - 1UL)

#define COLOUR_BACKGROUND (0x0000U)

_Static_assert((LCD_TEXT_ROWS * LCD_FONT16_HEIGHT) <= LCD_PANEL_HEIGHT, "Too many rows");
_Static_assert((LCD_TEXT_COLUMNS * LCD_FONT16_WIDTH) <= LCD_PANEL_WIDTH, "Too many columns");
_Static_assert(LCD_TEXT_COLUMNS < 32U, "The columns of a row must fit in one uint32_t");
_Static_assert((BLOCK_WIDTH * BLOCK_HEIGHT) <= CELL_PIXELS, "A block must fit in the buffer");
_Static_assert((LCD_PANEL_WIDTH % BLOCK_WIDTH) == 0U, "The blocks must fill a row");
_Static_assert((LCD_PANEL_HEIGHT % BLOCK_HEIGHT) == 0U, "The blocks must fill a column");

static const uint16_t s_colours[LCD_TEXT_STYLE_COUNT] = { /* RGB565. */
    [LCD_TEXT_NORMAL] = 0xFFFFU, [LCD_TEXT_TITLE] = 0x07FFU,   [LCD_TEXT_DIM] = 0x8C71U,
    [LCD_TEXT_GOOD] = 0x07E0U,   [LCD_TEXT_WARNING] = 0xFFE0U, [LCD_TEXT_BAD] = 0xF800U,
};

static char s_text[LCD_TEXT_ROWS][LCD_TEXT_COLUMNS];
static lcd_text_style_t s_style[LCD_TEXT_ROWS];
static uint32_t s_dirty[LCD_TEXT_ROWS]; /* One bit per character that must be drawn. */
static uint32_t s_cleared_blocks;
static uint8_t s_pixels[CELL_PIXELS * BYTES_PER_PIXEL]; /* Read by the DMA while BUSY. */

void lcd_text_init(void)
{
    (void)memset(s_text, ' ', sizeof(s_text));
    (void)memset(s_dirty, 0, sizeof(s_dirty));
    for (uint32_t row = 0U; row < LCD_TEXT_ROWS; row++) {
        s_style[row] = LCD_TEXT_NORMAL;
    }
    s_cleared_blocks = 0U;
}

app_error_t lcd_text_set_row(uint32_t row, lcd_text_style_t style, const char *text)
{
    bool ended = false;

    if ((row >= LCD_TEXT_ROWS) || ((uint32_t)style >= (uint32_t)LCD_TEXT_STYLE_COUNT) ||
        (text == NULL)) {
        return APP_ERR_PARAM;
    }
    if (s_style[row] != style) {
        s_style[row] = style;
        s_dirty[row] = ALL_COLUMNS;
    }
    for (uint32_t column = 0U; column < LCD_TEXT_COLUMNS; column++) {
        char c = ' ';

        ended = ended || (text[column] == '\0');
        if (!ended) {
            c = text[column];
        }
        if (s_text[row][column] != c) {
            s_text[row][column] = c;
            s_dirty[row] |= 1UL << column;
        }
    }
    return APP_OK;
}

static void clear_block(uint32_t now_ms)
{
    const lcd_area_t area = {
        .x = (uint16_t)((s_cleared_blocks % BLOCKS_PER_ROW) * BLOCK_WIDTH),
        .y = (uint16_t)((s_cleared_blocks / BLOCKS_PER_ROW) * BLOCK_HEIGHT),
        .width = BLOCK_WIDTH,
        .height = BLOCK_HEIGHT,
    };

    (void)memset(s_pixels, 0, sizeof(s_pixels)); /* COLOUR_BACKGROUND is black. */
    if (lcd_panel_draw(&area, s_pixels, now_ms) == APP_OK) {
        s_cleared_blocks++;
    }
}

static void render(char c, uint16_t colour)
{
    const uint8_t *glyph = lcd_font16_glyph(c);
    uint8_t *out = s_pixels;

    for (uint32_t y = 0U; y < LCD_FONT16_HEIGHT; y++) {
        uint32_t bits = ((uint32_t)glyph[0] << BITS_PER_BYTE) | glyph[1];

        glyph += LCD_FONT16_ROW_BYTES;
        for (uint32_t x = 0U; x < LCD_FONT16_WIDTH; x++) {
            const uint16_t pixel = ((bits & ROW_LEFT_BIT) != 0U) ? colour : COLOUR_BACKGROUND;

            *out++ = (uint8_t)(pixel >> BITS_PER_BYTE);
            *out++ = (uint8_t)pixel;
            bits <<= 1U;
        }
    }
}

static void draw_character(uint32_t row, uint32_t column, uint32_t now_ms)
{
    const lcd_area_t area = {
        .x = (uint16_t)(LEFT_MARGIN + (column * LCD_FONT16_WIDTH)),
        .y = (uint16_t)(row * LCD_FONT16_HEIGHT),
        .width = LCD_FONT16_WIDTH,
        .height = LCD_FONT16_HEIGHT,
    };

    render(s_text[row][column], s_colours[s_style[row]]);
    if (lcd_panel_draw(&area, s_pixels, now_ms) == APP_OK) {
        s_dirty[row] &= ~(1UL << column);
    }
}

static void draw_next(uint32_t now_ms)
{
    for (uint32_t row = 0U; row < LCD_TEXT_ROWS; row++) {
        for (uint32_t column = 0U; (column < LCD_TEXT_COLUMNS) && (s_dirty[row] != 0U); column++) {
            if ((s_dirty[row] & (1UL << column)) != 0U) {
                draw_character(row, column, now_ms);
                return;
            }
        }
    }
}

lcd_panel_state_t lcd_text_process(uint32_t now_ms)
{
    const lcd_panel_state_t state = lcd_panel_process(now_ms);

    /* Only now is s_pixels free to be changed. */
    if (state == LCD_PANEL_READY) {
        if (s_cleared_blocks < BLOCK_COUNT) {
            clear_block(now_ms);
        } else {
            draw_next(now_ms);
        }
    }
    return state;
}

bool lcd_text_is_drawn(void)
{
    if (s_cleared_blocks < BLOCK_COUNT) {
        return false;
    }
    for (uint32_t row = 0U; row < LCD_TEXT_ROWS; row++) {
        if (s_dirty[row] != 0U) {
            return false;
        }
    }
    return true;
}
