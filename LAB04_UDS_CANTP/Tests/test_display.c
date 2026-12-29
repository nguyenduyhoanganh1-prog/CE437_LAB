/**
 * @file  test_display.c
 * @brief Host tests of display, lcd_text and lcd_panel.
 *
 * lcd_port is replaced by a simulated panel: it understands the commands of
 * both controllers and keeps the pixels where they are on the glass, so the tests
 * read what a person would read. "test_display.exe demo <file.ppm>" saves the
 * picture.
 *
 * NOT part of the firmware build. Run with: sh Tests/run_tests.sh
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bus_monitor.h"
#include "check.h"
#include "diag_link.h"
#include "diag_log.h"
#include "display.h"
#include "ecu_app.h"
#include "lcd_config.h"
#include "lcd_font16.h"
#include "lcd_panel.h"
#include "lcd_port.h"
#include "lcd_text.h"
#include "tester_app.h"

#define LEFT_MARGIN (6U)
#define GLASS_COLUMNS (240U) /* The glass itself is upright. */
#define GLASS_ROWS    (320U)
#define SWAP_XY       (0x20U) /* Bits of the memory access register, both controllers. */
#define MIRROR_COLUMN (0x40U)
#define MIRROR_ROW    (0x80U)
#define BLACK       (0x0000U)
#define START_MS    (UINT32_MAX - 300U) /* The tick overflows during the start-up. */
#define SETTLE_MS   (2500U)
#define DMA_PASSES  (3U) /* Passes of the main loop until a transfer is finished. */
#define DMA_MAX     (512U)
#define FREE_ROW    (2U) /* Not used by display.c. */

static struct {
    uint32_t now;
    lcd_panel_type_t type; /* The controller that is really mounted. */
    uint16_t glass[GLASS_ROWS][GLASS_COLUMNS];
    uint8_t access; /* Memory access register: how addresses map to the glass. */
    uint16_t x0, x1, y0, y1;
    bool memory_write; /* The last command was "write memory". */
    bool in_reset;
    uint32_t reset_ms;
    uint32_t released_ms;
    uint32_t first_command_ms;
    uint32_t commands;
    uint8_t command_log[128];
    uint8_t hx[256];
    bool inverted;
    bool display_on;
    bool backlight;
    bool dark_until_drawn; /* False if garbage could have been seen. */
    uint32_t busy; /* Passes left; the DMA still reads the buffer. */
    const uint8_t *dma_source;
    uint8_t dma_copy[DMA_MAX]; /* Content at the start of the transfer. */
    size_t dma_length;
    uint32_t pixels_sent;
    bool fail_write;
    bool fail_transfer;
} lcd;

/* What the rest of the application reports. */
static struct {
    ecu_app_status_t ecu;
    app_error_t adc_result;
    did_adc_t adc;
    diag_link_progress_t progress;
    bool auto_read;
    bool faulty;
    char log[1024];
} app;

/* ---------- Simulated panel ---------- */

void lcd_port_init(void) {}

void lcd_port_set_reset(bool active)
{
    lcd.in_reset = active;
    if (active) {
        lcd.reset_ms = lcd.now;
    } else {
        lcd.released_ms = lcd.now;
    }
}

/* The picture is turned 90 degrees clockwise on the upright glass: its top edge is
 * the right edge of the glass. Not derived from the access register on purpose. */
static uint16_t pixel_at(uint32_t x, uint32_t y)
{
    return (LCD_CONFIG_UPSIDE_DOWN != 0) ? lcd.glass[GLASS_ROWS - 1U - x][y]
                                         : lcd.glass[x][GLASS_COLUMNS - 1U - y];
}

/* What the controller does with one address. */
static void set_pixel(uint32_t x, uint32_t y, uint16_t colour)
{
    const bool swap = (lcd.access & SWAP_XY) != 0U;
    uint32_t column = swap ? y : x;
    uint32_t row = swap ? x : y;

    if ((column >= GLASS_COLUMNS) || (row >= GLASS_ROWS)) {
        CHECK(false);
        return;
    }
    if ((lcd.access & MIRROR_COLUMN) != 0U) {
        column = GLASS_COLUMNS - 1U - column;
    }
    if ((lcd.access & MIRROR_ROW) != 0U) {
        row = GLASS_ROWS - 1U - row;
    }
    lcd.glass[row][column] = colour;
}

static uint32_t count_not_black(void)
{
    uint32_t n = 0U;

    for (uint32_t y = 0U; y < LCD_PANEL_HEIGHT; y++) {
        for (uint32_t x = 0U; x < LCD_PANEL_WIDTH; x++) {
            n += (pixel_at(x, y) != BLACK) ? 1U : 0U;
        }
    }
    return n;
}

void lcd_port_set_backlight(bool on) { lcd.backlight = on; }

static void st7789_command(uint8_t command, const uint8_t *data, size_t length)
{
    switch (command) {
    case 0x2A:
        CHECK(length == 4U);
        lcd.x0 = (uint16_t)((data[0] << 8) | data[1]);
        lcd.x1 = (uint16_t)((data[2] << 8) | data[3]);
        break;
    case 0x2B:
        CHECK(length == 4U);
        lcd.y0 = (uint16_t)((data[0] << 8) | data[1]);
        lcd.y1 = (uint16_t)((data[2] << 8) | data[3]);
        break;
    case 0x36:
        CHECK(length == 1U);
        lcd.access = data[0];
        break;
    case 0x20:
    case 0x21:
        lcd.inverted = (command == 0x21);
        break;
    case 0x29:
        lcd.display_on = true;
        break;
    default:
        break;
    }
    lcd.memory_write = (command == 0x2C);
}

static void hx8347d_command(uint8_t command, const uint8_t *data, size_t length)
{
    lcd.memory_write = (command == 0x22);
    if (lcd.memory_write) {
        return;
    }
    CHECK(length == 1U); /* Every register of this controller has one byte. */
    lcd.hx[command] = data[0];
    lcd.x0 = (uint16_t)((lcd.hx[0x02] << 8) | lcd.hx[0x03]);
    lcd.x1 = (uint16_t)((lcd.hx[0x04] << 8) | lcd.hx[0x05]);
    lcd.y0 = (uint16_t)((lcd.hx[0x06] << 8) | lcd.hx[0x07]);
    lcd.y1 = (uint16_t)((lcd.hx[0x08] << 8) | lcd.hx[0x09]);
    lcd.access = lcd.hx[0x16];
    lcd.display_on = (lcd.hx[0x28] == 0x3F);
}

app_error_t lcd_port_write(uint8_t command, const uint8_t *data, size_t length)
{
    CHECK(!lcd.in_reset);
    CHECK(lcd.busy == 0U);
    CHECK(length <= LCD_PORT_WRITE_MAX);
    if (lcd.fail_write) {
        return APP_ERR_HAL;
    }
    if (lcd.commands == 0U) {
        lcd.first_command_ms = lcd.now;
    }
    if (lcd.commands < sizeof(lcd.command_log)) {
        lcd.command_log[lcd.commands] = command;
    }
    lcd.commands++;
    if (lcd.type == LCD_PANEL_ST7789) {
        st7789_command(command, data, length);
    } else {
        hx8347d_command(command, data, length);
    }
    return APP_OK;
}

app_error_t lcd_port_send_pixels(const uint8_t *pixels, size_t length, uint32_t now_ms)
{
    CHECK(now_ms == lcd.now);
    CHECK(lcd.busy == 0U);
    CHECK(lcd.memory_write);
    CHECK((lcd.x1 < LCD_PANEL_WIDTH) && (lcd.y1 < LCD_PANEL_HEIGHT));
    CHECK(length == (((uint32_t)lcd.x1 - lcd.x0 + 1U) * ((uint32_t)lcd.y1 - lcd.y0 + 1U) * 2U));
    if (length > DMA_MAX) {
        CHECK(false);
        return APP_ERR_PARAM;
    }
    lcd.dma_source = pixels;
    lcd.dma_length = length;
    memcpy(lcd.dma_copy, pixels, length);
    lcd.busy = DMA_PASSES;
    return APP_OK;
}

static void finish_transfer(void)
{
    const uint32_t width = (uint32_t)lcd.x1 - lcd.x0 + 1U;
    const uint8_t *pixels = lcd.dma_source;

    /* The DMA reads the buffer until now, so nobody may have touched it. */
    CHECK(memcmp(pixels, lcd.dma_copy, lcd.dma_length) == 0);
    for (uint32_t i = 0U; i < (lcd.dma_length / 2U); i++) {
        const uint32_t x = lcd.x0 + (i % width);
        const uint32_t y = lcd.y0 + (i / width);

        set_pixel(x, y, (uint16_t)((pixels[2U * i] << 8) | pixels[(2U * i) + 1U]));
    }
    lcd.pixels_sent += (uint32_t)(lcd.dma_length / 2U);
}

lcd_port_state_t lcd_port_poll(uint32_t now_ms)
{
    (void)now_ms;
    if (lcd.busy == 0U) {
        return LCD_PORT_IDLE;
    }
    lcd.busy--;
    if (lcd.busy > 0U) {
        return LCD_PORT_BUSY;
    }
    if (lcd.fail_transfer) { /* Only a transfer that was started can fail. */
        return LCD_PORT_FAILED;
    }
    finish_transfer();
    return LCD_PORT_IDLE;
}

/* ---------- Simulated application ---------- */

ecu_app_status_t ecu_app_get_status(uint32_t now_ms)
{
    CHECK(now_ms == lcd.now);
    return app.ecu;
}

app_error_t tester_app_get_adc(did_adc_t *value)
{
    *value = app.adc;
    return app.adc_result;
}

bool tester_app_is_auto(void) { return app.auto_read; }
diag_link_progress_t diag_link_get_progress(void) { return app.progress; }
bool bus_monitor_is_faulty(void) { return app.faulty; }

void diag_log(const char *tag, const char *format, ...)
{
    const size_t used = strlen(app.log);
    va_list arguments;

    CHECK(strcmp(tag, "LCD") == 0);
    va_start(arguments, format);
    (void)vsnprintf(&app.log[used], sizeof(app.log) - used, format, arguments);
    va_end(arguments);
}

/* ---------- Helpers ---------- */

static void power_on(lcd_panel_type_t mounted)
{
    memset(&lcd, 0, sizeof(lcd));
    memset(lcd.glass, 0xA5, sizeof(lcd.glass)); /* The panel RAM starts with garbage. */
    memset(&app, 0, sizeof(app));
    lcd.type = mounted;
    lcd.now = START_MS;
    lcd.dark_until_drawn = true;
    app.adc_result = APP_ERR_EMPTY;
    app.ecu = (ecu_app_status_t){.security = SEC_LOCKED, .config = {1, 2, 3, 4, 5, 6}};
}

/* Eight passes of the main loop per millisecond. */
static void run(uint32_t ms)
{
    for (uint32_t i = 0U; i < (ms * 8U); i++) {
        if ((i % 8U) == 0U) {
            lcd.now++;
        }
        display_process(lcd.now);
        if (lcd.backlight && (lcd.pixels_sent < (240U * 320U))) {
            lcd.dark_until_drawn = false;
        }
    }
}

static void boot(void)
{
    power_on(LCD_CONFIG_PANEL);
    CHECK(display_init(lcd.now) == APP_OK);
    run(SETTLE_MS);
}

/* Compare one character cell of the picture with the font. */
static bool cell_shows(uint32_t row, uint32_t column, char c)
{
    const uint8_t *glyph = lcd_font16_glyph(c);

    for (uint32_t y = 0U; y < LCD_FONT16_HEIGHT; y++) {
        const uint32_t bits = ((uint32_t)glyph[2U * y] << 8) | glyph[(2U * y) + 1U];

        for (uint32_t x = 0U; x < LCD_FONT16_WIDTH; x++) {
            const bool ink = ((bits >> (15U - x)) & 1U) != 0U;
            const uint32_t px = LEFT_MARGIN + (column * LCD_FONT16_WIDTH) + x;

            if (ink != (pixel_at(px, (row * LCD_FONT16_HEIGHT) + y) != BLACK)) {
                return false;
            }
        }
    }
    return true;
}

static const char *read_row(uint32_t row)
{
    static char text[LCD_TEXT_COLUMNS + 1U];

    for (uint32_t column = 0U; column < LCD_TEXT_COLUMNS; column++) {
        text[column] = '?';
        for (char c = ' '; c <= '~'; c++) {
            if (cell_shows(row, column, c)) {
                text[column] = c;
                break;
            }
        }
    }
    text[LCD_TEXT_COLUMNS] = '\0';
    return text;
}

static bool screen_has(const char *text)
{
    for (uint32_t row = 0U; row < LCD_TEXT_ROWS; row++) {
        if (strstr(read_row(row), text) != NULL) {
            return true;
        }
    }
    return false;
}

/* Colour of the first inked pixel in the row that contains the text. */
static uint16_t colour_of(const char *text)
{
    for (uint32_t row = 0U; row < LCD_TEXT_ROWS; row++) {
        if (strstr(read_row(row), text) == NULL) {
            continue;
        }
        for (uint32_t y = row * LCD_FONT16_HEIGHT; y < ((row + 1U) * LCD_FONT16_HEIGHT); y++) {
            for (uint32_t x = 0U; x < LCD_PANEL_WIDTH; x++) {
                if (pixel_at(x, y) != BLACK) {
                    return pixel_at(x, y);
                }
            }
        }
    }
    return BLACK;
}

/* ---------- lcd_panel ---------- */

static void test_start_up_of_both_controllers(void)
{
    static const uint8_t pixels[2U * 3U * 2U] = {0xF8, 0x00, 0x07, 0xE0, 0x00, 0x1F};
    const lcd_area_t corner = {.x = 318U, .y = 237U, .width = 2U, .height = 3U};

    for (uint32_t type = 0U; type < (uint32_t)LCD_PANEL_TYPE_COUNT; type++) {
        uint32_t passes = 0U;

        power_on((lcd_panel_type_t)type);
        CHECK(lcd_panel_init((lcd_panel_type_t)type, lcd.now) == APP_OK);
        CHECK(lcd.in_reset);
        CHECK(lcd_panel_draw(&corner, pixels, lcd.now) == APP_ERR_STATE);
        while ((lcd_panel_process(lcd.now) == LCD_PANEL_STARTING) && (passes < 5000U)) {
            lcd.now++;
            passes++;
        }
        CHECK(lcd_panel_process(lcd.now) == LCD_PANEL_READY);
        CHECK((lcd.now - START_MS) < 1000U);
        CHECK((lcd.released_ms - lcd.reset_ms) >= 100U);
        CHECK((lcd.first_command_ms - lcd.released_ms) >= 100U);
        CHECK(lcd.display_on);

        CHECK(lcd_panel_draw(&corner, pixels, lcd.now) == APP_OK);
        CHECK(lcd_panel_process(lcd.now) == LCD_PANEL_BUSY);
        CHECK(lcd_panel_draw(&corner, pixels, lcd.now) == APP_ERR_STATE);
        CHECK(lcd_panel_process(lcd.now) == LCD_PANEL_BUSY);
        CHECK(lcd_panel_process(lcd.now) == LCD_PANEL_READY);
        CHECK(pixel_at(318U, 237U) == 0xF800U);
        CHECK(pixel_at(319U, 237U) == 0x07E0U);
        CHECK(pixel_at(318U, 238U) == 0x001FU);
        CHECK(pixel_at(317U, 237U) == 0xA5A5U); /* Nothing beside the area. */
    }
}

/* Where the corners of the picture are on the upright glass. */
static void test_picture_is_turned_clockwise(void)
{
    static const uint8_t red[2] = {0xF8, 0x00};
    static const uint8_t green[2] = {0x07, 0xE0};
    const lcd_area_t top_left = {.x = 0U, .y = 0U, .width = 1U, .height = 1U};
    const lcd_area_t top_right = {.x = 319U, .y = 0U, .width = 1U, .height = 1U};
    const uint32_t first = (LCD_CONFIG_UPSIDE_DOWN != 0) ? 319U : 0U;
    const uint32_t top = (LCD_CONFIG_UPSIDE_DOWN != 0) ? 0U : 239U;

    for (uint32_t type = 0U; type < (uint32_t)LCD_PANEL_TYPE_COUNT; type++) {
        power_on((lcd_panel_type_t)type);
        CHECK(lcd_panel_init((lcd_panel_type_t)type, lcd.now) == APP_OK);
        for (uint32_t i = 0U; i < 1000U; i++) {
            lcd.now++;
            (void)lcd_panel_process(lcd.now);
        }
        CHECK(lcd_panel_draw(&top_left, red, lcd.now) == APP_OK);
        for (uint32_t i = 0U; i < DMA_PASSES; i++) {
            (void)lcd_panel_process(lcd.now);
        }
        CHECK(lcd_panel_draw(&top_right, green, lcd.now) == APP_OK);
        for (uint32_t i = 0U; i < DMA_PASSES; i++) {
            (void)lcd_panel_process(lcd.now);
        }
        CHECK(lcd.glass[first][top] == 0xF800U);
        CHECK(lcd.glass[319U - first][top] == 0x07E0U);
    }
}

static void test_st7789_order(void)
{
    static const uint8_t order[] = {0x01, 0x11, 0x3A, 0x36,
                                    (LCD_CONFIG_ST7789_INVERT != 0) ? 0x21 : 0x20, 0x13, 0x29};

    power_on(LCD_PANEL_ST7789);
    CHECK(lcd_panel_init(LCD_PANEL_ST7789, lcd.now) == APP_OK);
    for (uint32_t i = 0U; i < 1000U; i++) {
        lcd.now++;
        (void)lcd_panel_process(lcd.now);
    }
    CHECK(lcd.commands == sizeof(order));
    CHECK(memcmp(lcd.command_log, order, sizeof(order)) == 0);
    CHECK(lcd.inverted == (LCD_CONFIG_ST7789_INVERT != 0));
}

static void test_panel_arguments(void)
{
    static const uint8_t pixels[2] = {0};
    const lcd_area_t too_wide = {.x = 319U, .y = 0U, .width = 2U, .height = 1U};
    const lcd_area_t too_high = {.x = 0U, .y = 239U, .width = 1U, .height = 2U};
    const lcd_area_t empty = {.x = 0U, .y = 0U, .width = 0U, .height = 1U};
    const lcd_area_t flat = {.x = 0U, .y = 0U, .width = 1U, .height = 0U};
    const lcd_area_t overflow = {.x = 1U, .y = 0U, .width = 65535U, .height = 1U};
    const lcd_area_t good = {.x = 0U, .y = 0U, .width = 1U, .height = 1U};

    boot();
    CHECK(lcd_panel_draw(&too_wide, pixels, lcd.now) == APP_ERR_PARAM);
    CHECK(lcd_panel_draw(&too_high, pixels, lcd.now) == APP_ERR_PARAM);
    CHECK(lcd_panel_draw(&empty, pixels, lcd.now) == APP_ERR_PARAM);
    CHECK(lcd_panel_draw(&flat, pixels, lcd.now) == APP_ERR_PARAM);
    CHECK(lcd_panel_draw(&overflow, pixels, lcd.now) == APP_ERR_PARAM);
    CHECK(lcd_panel_draw(NULL, pixels, lcd.now) == APP_ERR_PARAM);
    CHECK(lcd_panel_draw(&good, NULL, lcd.now) == APP_ERR_PARAM);
    CHECK(lcd_panel_init(LCD_PANEL_TYPE_COUNT, lcd.now) == APP_ERR_PARAM);
    CHECK(strcmp(lcd_panel_type_text(LCD_PANEL_ST7789), "ST7789") == 0);
    CHECK(strcmp(lcd_panel_type_text(LCD_PANEL_HX8347D), "HX8347D") == 0);
    CHECK(strcmp(lcd_panel_type_text(LCD_PANEL_TYPE_COUNT), "?") == 0);
}

/* ---------- lcd_text ---------- */

static void test_font(void)
{
    const uint8_t *blank = lcd_font16_glyph(' ');

    CHECK(lcd_font16_glyph('\x01') == lcd_font16_glyph('?'));
    CHECK(lcd_font16_glyph((char)0xE9) == lcd_font16_glyph('?'));
    for (uint32_t i = 0U; i < LCD_FONT16_GLYPH_SIZE; i++) {
        CHECK(blank[i] == 0U);
    }
    for (char c = '!'; c <= '~'; c++) { /* Every character has its own shape. */
        CHECK(memcmp(lcd_font16_glyph(c), lcd_font16_glyph((char)(c - 1)),
                     LCD_FONT16_GLYPH_SIZE) != 0);
    }
}

static void test_text_rows(void)
{
    boot();
    CHECK(lcd_text_set_row(FREE_ROW, LCD_TEXT_NORMAL, "12345678901234567890123456789012") == APP_OK);
    CHECK(!lcd_text_is_drawn());
    run(20U);
    CHECK(lcd_text_is_drawn());
    CHECK(strcmp(read_row(FREE_ROW), "1234567890123456789012345678") == 0);
    CHECK(lcd_text_set_row(FREE_ROW, LCD_TEXT_NORMAL, "12") == APP_OK);
    run(20U);
    CHECK(strcmp(read_row(FREE_ROW), "12                          ") == 0);

    lcd.pixels_sent = 0U;
    CHECK(lcd_text_set_row(FREE_ROW, LCD_TEXT_NORMAL, "13") == APP_OK);
    run(20U);
    CHECK(lcd.pixels_sent == (LCD_FONT16_WIDTH * LCD_FONT16_HEIGHT)); /* One character. */
    CHECK(lcd_text_set_row(FREE_ROW, LCD_TEXT_NORMAL, "13") == APP_OK);
    CHECK(lcd_text_is_drawn()); /* Same text: nothing to do. */

    CHECK(lcd_text_set_row(LCD_TEXT_ROWS, LCD_TEXT_NORMAL, "x") == APP_ERR_PARAM);
    CHECK(lcd_text_set_row(0U, LCD_TEXT_STYLE_COUNT, "x") == APP_ERR_PARAM);
    CHECK(lcd_text_set_row(0U, LCD_TEXT_NORMAL, NULL) == APP_ERR_PARAM);
}

/* ---------- display ---------- */

static void test_first_screen(void)
{
    boot();
    CHECK(lcd.backlight);
    CHECK(lcd.dark_until_drawn);
    CHECK(screen_has("LAB04 UDS / CAN-TP"));
    CHECK(screen_has("BUS OK"));
    CHECK(screen_has("no data"));
    CHECK(screen_has("01 02 | 03 04 | 05 06"));
    CHECK(screen_has("LOCKED"));
    CHECK(screen_has("idle"));
    CHECK(screen_has("AUTO READ OFF"));
    CHECK(count_not_black() < (240U * 320U / 5U)); /* The garbage is gone. */
    for (uint32_t y = 0U; y < LCD_PANEL_HEIGHT; y++) { /* Margins as well. */
        CHECK((pixel_at(0U, y) == BLACK) && (pixel_at(LCD_PANEL_WIDTH - 1U, y) == BLACK));
    }
    CHECK(strstr(app.log, lcd_panel_type_text(LCD_CONFIG_PANEL)) != NULL);
}

static void test_adc_rows(void)
{
    boot();
    app.adc_result = APP_OK;
    app.adc = did_adc_from_raw(2080U);
    run(100U);
    CHECK(screen_has("raw 2080"));
    CHECK(screen_has("1676 mV"));
    CHECK(screen_has("level OK"));
    app.adc = did_adc_from_raw(100U);
    run(100U);
    CHECK(screen_has("raw 100 "));
    CHECK(screen_has("level LOW"));
    app.adc = did_adc_from_raw(4095U);
    run(100U);
    CHECK(screen_has("3300 mV"));
    CHECK(screen_has("level HIGH"));
    CHECK(colour_of("level HIGH") == 0xF800U);
    app.adc_result = APP_ERR_EMPTY; /* The last read failed: never show an old value. */
    run(100U);
    CHECK(!screen_has("HIGH"));
    CHECK(screen_has("no data"));
}

static void test_security_rows(void)
{
    boot();
    CHECK(colour_of("LOCKED") == 0xF800U);
    app.ecu.security = SEC_WAIT_KEY;
    run(100U);
    CHECK(screen_has("WAIT KEY"));
    app.ecu.security = SEC_UNLOCKED;
    run(100U);
    CHECK(screen_has("UNLOCKED"));
    CHECK(colour_of("UNLOCKED") == 0x07E0U);
    app.ecu.security = SEC_LOCKED;
    app.ecu.lockout_left_ms = 9001U;
    run(100U);
    CHECK(!screen_has("UNLOCKED"));
    CHECK(screen_has("lockout 10 s")); /* Rounded up, so 0 means over. */
    app.ecu.lockout_left_ms = 1U;
    run(100U);
    CHECK(screen_has("lockout 1 s"));
    app.ecu.lockout_left_ms = 0U;
    run(100U);
    CHECK(!screen_has("lockout"));
}

static uint32_t bar_length(void)
{
    uint32_t longest = 0U;

    for (uint32_t row = 0U; row < LCD_TEXT_ROWS; row++) {
        uint32_t n = 0U;

        for (uint32_t column = 0U; column < LCD_TEXT_COLUMNS; column++) {
            n += cell_shows(row, column, LCD_TEXT_BLOCK) ? 1U : 0U;
        }
        longest = (n > longest) ? n : longest;
    }
    return longest;
}

static void test_transport_rows(void)
{
    boot();
    CHECK(bar_length() == 0U);
    app.progress = (diag_link_progress_t){DIAG_LINK_TP_RUNNING, 6U, 9U};
    run(100U);
    CHECK(screen_has("6/9 bytes"));
    CHECK(bar_length() == 18U); /* 28 * 6 / 9. */
    app.progress = (diag_link_progress_t){DIAG_LINK_TP_DONE, 9U, 9U};
    app.ecu.config[0] = 0xABU;
    run(100U);
    CHECK(screen_has("9/9 bytes DONE"));
    CHECK(bar_length() == LCD_TEXT_COLUMNS);
    CHECK(screen_has("AB 02 | 03 04 | 05 06"));
    app.progress = (diag_link_progress_t){DIAG_LINK_TP_FAILED, 6U, 9U};
    run(100U);
    CHECK(screen_has("6/9 bytes FAILED"));
    CHECK(bar_length() == 18U);
    app.progress = (diag_link_progress_t){DIAG_LINK_TP_FAILED, 0U, 0U}; /* No division by 0. */
    run(100U);
    CHECK(bar_length() == 0U);
    app.progress = (diag_link_progress_t){DIAG_LINK_TP_FAILED, 9U, 4U}; /* Never beyond the row. */
    run(100U);
    CHECK(bar_length() == LCD_TEXT_COLUMNS);
}

static void test_bus_and_auto_rows(void)
{
    boot();
    app.faulty = true;
    app.auto_read = true;
    run(100U);
    CHECK(screen_has("BUS FAULT"));
    CHECK(colour_of("BUS FAULT") == 0xF800U);
    CHECK(screen_has("AUTO READ ON"));
}

static uint32_t spi_errors_logged(void)
{
    uint32_t n = 0U;

    for (const char *p = strstr(app.log, "SPI error"); p != NULL; p = strstr(p + 1, "SPI error")) {
        n++;
    }
    return n;
}

static void test_spi_failure_is_reported_once(void)
{
    power_on(LCD_CONFIG_PANEL); /* During the start-up. */
    lcd.fail_write = true;
    CHECK(display_init(lcd.now) == APP_OK);
    run(SETTLE_MS);
    CHECK(spi_errors_logged() == 1U);
    CHECK(!lcd.backlight);

    boot(); /* While pixels are sent. */
    lcd.fail_transfer = true;
    run(100U);
    CHECK(spi_errors_logged() == 0U); /* Nothing was sent. */
    app.faulty = true;
    run(100U);
    CHECK(spi_errors_logged() == 1U);
    CHECK(!lcd.backlight);

    boot(); /* While a window is set. */
    lcd.fail_write = true;
    app.faulty = true;
    run(100U);
    CHECK(spi_errors_logged() == 1U);
    CHECK(!lcd.backlight);
}

static int save_picture(const char *path)
{
    FILE *file;

    boot();
    app.adc_result = APP_OK;
    app.adc = did_adc_from_raw(2080U);
    app.ecu.security = SEC_UNLOCKED;
    app.progress = (diag_link_progress_t){DIAG_LINK_TP_RUNNING, 6U, 9U};
    app.auto_read = true;
    run(200U);
    file = fopen(path, "wb");
    if (file == NULL) {
        return EXIT_FAILURE;
    }
    fprintf(file, "P6\n%u %u\n255\n", LCD_PANEL_WIDTH, LCD_PANEL_HEIGHT);
    for (uint32_t i = 0U; i < (LCD_PANEL_WIDTH * LCD_PANEL_HEIGHT); i++) {
        const uint16_t c = pixel_at(i % LCD_PANEL_WIDTH, i / LCD_PANEL_WIDTH);
        const uint8_t rgb[3] = {(uint8_t)((c >> 11) << 3), (uint8_t)(((c >> 5) & 0x3F) << 2),
                                (uint8_t)((c & 0x1F) << 3)};

        (void)fwrite(rgb, 1U, sizeof(rgb), file);
    }
    return (fclose(file) == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int argc, char **argv)
{
    if ((argc > 2) && (strcmp(argv[1], "demo") == 0)) {
        return save_picture(argv[2]);
    }
    test_start_up_of_both_controllers();
    test_picture_is_turned_clockwise();
    test_st7789_order();
    test_panel_arguments();
    test_font();
    test_text_rows();
    test_first_screen();
    test_adc_rows();
    test_security_rows();
    test_transport_rows();
    test_bus_and_auto_rows();
    test_spi_failure_is_reported_once();
    return check_report();
}
