/**
 * @file  lcd_graph.c
 * @brief Two curves of 160 points, 0..3300 mV, in the lower part of the LCD.
 */
#include "lcd_graph.h"

#include <string.h>

#include "lcd_panel.h"
#include "sample_queue.h"
#include "signal_filter.h"

#define BYTES_PER_PIXEL (2U)
#define BITS_PER_BYTE   (8U)
#define LAST_ROW        (LCD_GRAPH_HEIGHT - 1U)
#define GRID_DOT_PERIOD (4U) /* The threshold lines are dotted. */

#define COLOUR_CH0       (0x07E0U) /* Green, like the text of CH0. */
#define COLOUR_CH1       (0xF800U) /* Red, like the text of CH1. */
#define COLOUR_AXIS      (0x8C71U) /* Grey. */
#define COLOUR_THRESHOLD (0x4A69U) /* Dark grey. */

_Static_assert((LCD_GRAPH_POINTS * LCD_GRAPH_POINT_WIDTH) == LCD_PANEL_WIDTH, "Wrong width");
_Static_assert((LCD_GRAPH_TOP + LCD_GRAPH_HEIGHT) <= LCD_PANEL_HEIGHT, "Wrong height");

static uint16_t s_points[LCD_GRAPH_POINTS][SAMPLE_CHANNELS]; /* Millivolts. */
static bool s_used[LCD_GRAPH_POINTS];
static bool s_dirty[LCD_GRAPH_POINTS];
static uint32_t s_dirty_count;
static uint32_t s_next; /* Column of the next point. */
static uint32_t s_scan; /* Where the search for a changed column goes on. */
static uint8_t s_pixels[LCD_GRAPH_POINT_WIDTH * LCD_GRAPH_HEIGHT * BYTES_PER_PIXEL];

static void mark(uint32_t column)
{
    if (!s_dirty[column]) {
        s_dirty[column] = true;
        s_dirty_count++;
    }
}

void lcd_graph_init(void)
{
    (void)memset(s_points, 0, sizeof(s_points));
    (void)memset(s_used, 0, sizeof(s_used));
    (void)memset(s_dirty, 0, sizeof(s_dirty));
    s_dirty_count = 0U;
    s_next = 0U;
    s_scan = 0U;
    for (uint32_t i = 0U; i < LCD_GRAPH_POINTS; i++) {
        mark(i);
    }
}

void lcd_graph_add(uint16_t ch0_mv, uint16_t ch1_mv)
{
    const uint32_t gap = (s_next + 1U) % LCD_GRAPH_POINTS;

    s_points[s_next][0] = ch0_mv;
    s_points[s_next][1] = ch1_mv;
    s_used[s_next] = true;
    mark(s_next);
    s_used[gap] = false; /* The oldest point becomes the writing position. */
    mark(gap);
    s_next = gap;
}

uint32_t lcd_graph_row(uint16_t millivolts)
{
    const uint32_t mv = (millivolts > LCD_GRAPH_FULL_MV) ? LCD_GRAPH_FULL_MV : millivolts;

    return LAST_ROW - (((mv * LAST_ROW) + (LCD_GRAPH_FULL_MV / 2U)) / LCD_GRAPH_FULL_MV);
}

static void set_pixel(uint32_t x, uint32_t y, uint16_t colour)
{
    uint8_t *pixel = &s_pixels[((y * LCD_GRAPH_POINT_WIDTH) + x) * BYTES_PER_PIXEL];

    pixel[0] = (uint8_t)(colour >> BITS_PER_BYTE);
    pixel[1] = (uint8_t)colour;
}

static void set_row(uint32_t y, uint16_t colour)
{
    for (uint32_t x = 0U; x < LCD_GRAPH_POINT_WIDTH; x++) {
        set_pixel(x, y, colour);
    }
}

static void render_grid(uint32_t column)
{
    set_row(0U, COLOUR_AXIS);
    set_row(LAST_ROW, COLOUR_AXIS);
    if ((column % GRID_DOT_PERIOD) == 0U) {
        set_row(lcd_graph_row(SIGNAL_LOW_MV), COLOUR_THRESHOLD);
        set_row(lcd_graph_row(SIGNAL_HIGH_MV), COLOUR_THRESHOLD);
    }
}

/* Vertical line from the previous point to this one, so that jumps stay connected. */
static void render_curve(uint32_t column, uint32_t channel, uint16_t colour)
{
    const uint32_t row = lcd_graph_row(s_points[column][channel]);
    uint32_t from = row;
    uint32_t to = row;

    if ((column > 0U) && s_used[column - 1U]) {
        const uint32_t before = lcd_graph_row(s_points[column - 1U][channel]);

        from = (before < row) ? before : row;
        to = (before > row) ? before : row;
    }
    for (uint32_t y = from; y <= to; y++) {
        set_row(y, colour);
    }
}

static void render(uint32_t column)
{
    (void)memset(s_pixels, 0, sizeof(s_pixels));
    render_grid(column);
    if (s_used[column]) {
        render_curve(column, 0U, COLOUR_CH0);
        render_curve(column, 1U, COLOUR_CH1);
    }
}

bool lcd_graph_draw_next(uint32_t now_ms)
{
    lcd_area_t area = {
        .y = LCD_GRAPH_TOP, .width = LCD_GRAPH_POINT_WIDTH, .height = LCD_GRAPH_HEIGHT,
    };

    if (s_dirty_count == 0U) {
        return false;
    }
    while (!s_dirty[s_scan]) {
        s_scan = (s_scan + 1U) % LCD_GRAPH_POINTS;
    }
    area.x = (uint16_t)(s_scan * LCD_GRAPH_POINT_WIDTH);
    render(s_scan);
    if (lcd_panel_draw(&area, s_pixels, now_ms) != APP_OK) {
        return false; /* Still dirty: tried again later. */
    }
    s_dirty[s_scan] = false;
    s_dirty_count--;
    return true;
}

bool lcd_graph_is_drawn(void)
{
    return (s_dirty_count == 0U);
}
