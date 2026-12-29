/**
 * @file  lcd_config.h
 * @brief The settings that depend on the LCD module and how it is mounted.
 */
#ifndef LCD_CONFIG_H
#define LCD_CONFIG_H

/* Waveshare: "The LCD driver uses HX8347D and ST7789". If the screen stays
 * blank although the backlight is on, use LCD_PANEL_HX8347D here. */
#define LCD_CONFIG_PANEL (LCD_PANEL_ST7789)

/* ST7789 only. If the text is on a WHITE background, change 1 to 0. */
#define LCD_CONFIG_ST7789_INVERT (1)

/* The picture is 320 x 240, turned 90 degrees clockwise on the upright module.
 * If it is upside down for you, change 0 to 1. */
#define LCD_CONFIG_UPSIDE_DOWN (0)

#endif /* LCD_CONFIG_H */
