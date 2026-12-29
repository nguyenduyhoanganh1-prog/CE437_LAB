/**
 * @file  lcd_graph.h
 * @brief Two curves of 160 points, 0..3300 mV, in the lower part of the LCD.
 *
 * The points are kept in a ring. A new point overwrites the oldest one and only
 * its column is drawn again, plus the empty column in front of it that marks the
 * writing position. So the picture does not flicker and costs little CPU time.
 */
#ifndef LCD_GRAPH_H
#define LCD_GRAPH_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"

#define LCD_GRAPH_POINTS       (160U)
#define LCD_GRAPH_POINT_WIDTH  (2U)   /* Pixels: 160 points fill the 320 pixels. */
#define LCD_GRAPH_TOP          (80U)  /* First pixel row; text rows 0..4 are above. */
#define LCD_GRAPH_HEIGHT       (160U)
#define LCD_GRAPH_FULL_MV      (3300U)

/** @brief Empty graph. All columns are drawn once, to show the grid. */
void lcd_graph_init(void);

/** @brief Add the newest point of both channels. */
void lcd_graph_add(uint16_t ch0_mv, uint16_t ch1_mv);

/**
 * @brief Draw the next changed column. Call only while the panel is ready.
 *
 * @return true if a transfer was started.
 */
bool lcd_graph_draw_next(uint32_t now_ms);

/** @brief True when the panel shows all points. */
bool lcd_graph_is_drawn(void);

/** @brief Pixel row inside the graph, 0 = top = 3300 mV. */
uint32_t lcd_graph_row(uint16_t millivolts);

#endif /* LCD_GRAPH_H */
