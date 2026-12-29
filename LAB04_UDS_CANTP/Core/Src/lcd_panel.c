/**
 * @file  lcd_panel.c
 * @brief Waveshare 2.8inch Resistive Touch LCD, 320 x 240, landscape, RGB565.
 *
 * Origin of the register values:
 *   ST7789   the sequence of Adafruit_ST7789.cpp (MIT licence); everything else
 *            keeps the reset value of the controller.
 *   HX8347D  the Waveshare/Seeed sequence in prenticedavid/Waveshare_HX8347D_kbv
 *            (LGPL 2.1). Gamma and voltages belong to the glass; do not change.
 */
#include "lcd_panel.h"

#include <stdbool.h>

#include "lcd_config.h"
#include "lcd_port.h"

/* With RST on the RESET pin of the board instead of PB2 these two do nothing. */
#define RESET_PULSE_MS (100U)
#define RESET_WAIT_MS  (120U)

#define NO_DATA (0U)
#define ONE     (1U)

#define BITS_PER_BYTE   (8U)
#define BYTES_PER_PIXEL (2U)

/* Memory access bits, the same for both controllers. The glass is upright, so x and
 * y are swapped and one of them is mirrored. The controller turns the picture; this
 * costs no CPU time. */
#define ACCESS_MIRROR_ROW    (0x80U)
#define ACCESS_MIRROR_COLUMN (0x40U)
#define ACCESS_SWAP_XY       (0x20U)
#define ACCESS_LANDSCAPE \
    (ACCESS_SWAP_XY | ((LCD_CONFIG_UPSIDE_DOWN != 0) ? ACCESS_MIRROR_ROW : ACCESS_MIRROR_COLUMN))
#define HX8347D_PANEL_BITS (0x18U) /* Scan direction and colour order of the glass. */

#define ST7789_COLUMN_SET (0x2AU)
#define ST7789_ROW_SET    (0x2BU)
#define ST7789_WRITE      (0x2CU)
#define ST7789_INVERT_OFF (0x20U)
#define ST7789_INVERT_ON  (0x21U)

#define HX8347D_WINDOW (0x02U) /* Eight registers: x0, x1, y0, y1, high byte first. */
#define HX8347D_WRITE  (0x22U)

typedef struct {
    uint8_t command;
    uint8_t length; /* NO_DATA or ONE. */
    uint8_t data;
    uint8_t delay_ms; /* Pause after the command. */
} step_t;

typedef struct {
    const step_t *steps;
    uint32_t step_count;
    app_error_t (*set_window)(const lcd_area_t *area); /* Ends with "write memory". */
    const char *name;
} driver_t;

typedef enum { PHASE_RESET = 0, PHASE_WAIT, PHASE_SETUP, PHASE_READY, PHASE_FAILED } phase_t;

static app_error_t st7789_set_window(const lcd_area_t *area);
static app_error_t hx8347d_set_window(const lcd_area_t *area);

static const step_t s_st7789_steps[] = {
    {0x01U, NO_DATA, 0U, 150U}, /* Software reset. */
    {0x11U, NO_DATA, 0U, 120U}, /* Sleep out. */
    {0x3AU, ONE, 0x55U, 10U},   /* 16 bits per pixel. */
    {0x36U, ONE, ACCESS_LANDSCAPE, 0U}, /* RGB order. */
    {(LCD_CONFIG_ST7789_INVERT != 0) ? ST7789_INVERT_ON : ST7789_INVERT_OFF, NO_DATA, 0U, 10U},
    {0x13U, NO_DATA, 0U, 10U},  /* Normal mode. */
    {0x29U, NO_DATA, 0U, 10U},  /* Display on. */
};

static const step_t s_hx8347d_steps[] = {
    {0x00U, ONE, 0xFFU, 0U}, {0x61U, ONE, 0xFFU, 0U}, {0x62U, ONE, 0xFFU, 0U},
    {0x63U, ONE, 0xFFU, 0U},
    /* Driving ability. */
    {0xEAU, ONE, 0x00U, 0U}, {0xEBU, ONE, 0x20U, 0U}, {0xECU, ONE, 0x0CU, 0U},
    {0xEDU, ONE, 0xC4U, 0U}, {0xE8U, ONE, 0x38U, 0U}, {0xE9U, ONE, 0x10U, 0U},
    {0xF1U, ONE, 0x01U, 0U}, {0xF2U, ONE, 0x10U, 0U},
    /* Gamma. */
    {0x40U, ONE, 0x01U, 0U}, {0x41U, ONE, 0x00U, 0U}, {0x42U, ONE, 0x00U, 0U},
    {0x43U, ONE, 0x10U, 0U}, {0x44U, ONE, 0x0EU, 0U}, {0x45U, ONE, 0x24U, 0U},
    {0x46U, ONE, 0x04U, 0U}, {0x47U, ONE, 0x50U, 0U}, {0x48U, ONE, 0x02U, 0U},
    {0x49U, ONE, 0x13U, 0U}, {0x4AU, ONE, 0x19U, 0U}, {0x4BU, ONE, 0x19U, 0U},
    {0x4CU, ONE, 0x16U, 0U}, {0x50U, ONE, 0x1BU, 0U}, {0x51U, ONE, 0x31U, 0U},
    {0x52U, ONE, 0x2FU, 0U}, {0x53U, ONE, 0x3FU, 0U}, {0x54U, ONE, 0x3FU, 0U},
    {0x55U, ONE, 0x3EU, 0U}, {0x56U, ONE, 0x2FU, 0U}, {0x57U, ONE, 0x7BU, 0U},
    {0x58U, ONE, 0x09U, 0U}, {0x59U, ONE, 0x06U, 0U}, {0x5AU, ONE, 0x06U, 0U},
    {0x5BU, ONE, 0x0CU, 0U}, {0x5CU, ONE, 0x1DU, 0U}, {0x5DU, ONE, 0xCCU, 0U},
    /* Supply voltages. */
    {0x1BU, ONE, 0x1BU, 0U}, {0x1AU, ONE, 0x01U, 0U}, {0x24U, ONE, 0x2FU, 0U},
    {0x25U, ONE, 0x57U, 0U}, {0x23U, ONE, 0x88U, 0U},
    /* Oscillator. */
    {0x18U, ONE, 0x34U, 0U}, {0x19U, ONE, 0x01U, 0U}, {0x01U, ONE, 0x00U, 0U},
    /* Power on step by step. */
    {0x1FU, ONE, 0x88U, 5U}, {0x1FU, ONE, 0x80U, 5U}, {0x1FU, ONE, 0x90U, 5U},
    {0x1FU, ONE, 0xD0U, 5U},
    /* 16 bits per pixel, panel type, display on, landscape. */
    {0x17U, ONE, 0x05U, 0U}, {0x36U, ONE, 0x00U, 0U}, {0x28U, ONE, 0x38U, 40U},
    {0x28U, ONE, 0x3FU, 0U}, {0x16U, ONE, ACCESS_LANDSCAPE | HX8347D_PANEL_BITS, 0U},
};

static const driver_t s_drivers[LCD_PANEL_TYPE_COUNT] = {
    [LCD_PANEL_ST7789] = {s_st7789_steps, sizeof(s_st7789_steps) / sizeof(s_st7789_steps[0]),
                          st7789_set_window, "ST7789"},
    [LCD_PANEL_HX8347D] = {s_hx8347d_steps, sizeof(s_hx8347d_steps) / sizeof(s_hx8347d_steps[0]),
                           hx8347d_set_window, "HX8347D"},
};

static const driver_t *s_driver;
static phase_t s_phase;
static bool s_sending;
static uint32_t s_step;
static uint32_t s_pause_ms; /* Of the last step. */
static uint32_t s_since_ms;

/* First and last pixel in one direction, as the controllers want it. */
static void put_range(uint8_t range[4], uint16_t first, uint16_t count)
{
    const uint16_t last = (uint16_t)(first + count - 1U);

    range[0] = (uint8_t)(first >> BITS_PER_BYTE);
    range[1] = (uint8_t)first;
    range[2] = (uint8_t)(last >> BITS_PER_BYTE);
    range[3] = (uint8_t)last;
}

static app_error_t st7789_set_window(const lcd_area_t *area)
{
    uint8_t range[4];
    app_error_t result;

    put_range(range, area->x, area->width);
    result = lcd_port_write(ST7789_COLUMN_SET, range, sizeof(range));
    if (result == APP_OK) {
        put_range(range, area->y, area->height);
        result = lcd_port_write(ST7789_ROW_SET, range, sizeof(range));
    }
    if (result == APP_OK) {
        result = lcd_port_write(ST7789_WRITE, NULL, 0U);
    }
    return result;
}

static app_error_t hx8347d_set_window(const lcd_area_t *area)
{
    uint8_t window[8];
    app_error_t result = APP_OK;

    put_range(&window[0], area->x, area->width);
    put_range(&window[4], area->y, area->height);
    for (uint8_t i = 0U; (i < sizeof(window)) && (result == APP_OK); i++) {
        result = lcd_port_write((uint8_t)(HX8347D_WINDOW + i), &window[i], ONE);
    }
    if (result == APP_OK) {
        result = lcd_port_write(HX8347D_WRITE, NULL, 0U);
    }
    return result;
}

/* ---------- Start-up ---------- */

/* A tick can be almost over when the pause starts, so ask for one more. */
static bool pause_is_over(uint32_t pause_ms, uint32_t now_ms)
{
    return (pause_ms == 0U) || ((uint32_t)(now_ms - s_since_ms) > pause_ms);
}

static void next_step(uint32_t now_ms)
{
    const step_t *step;

    if (!pause_is_over(s_pause_ms, now_ms)) {
        return;
    }
    if (s_step >= s_driver->step_count) {
        s_phase = PHASE_READY;
        return;
    }
    step = &s_driver->steps[s_step];
    if (lcd_port_write(step->command, &step->data, step->length) != APP_OK) {
        s_phase = PHASE_FAILED;
        return;
    }
    s_step++;
    s_pause_ms = step->delay_ms;
    s_since_ms = now_ms;
}

app_error_t lcd_panel_init(lcd_panel_type_t type, uint32_t now_ms)
{
    if ((uint32_t)type >= (uint32_t)LCD_PANEL_TYPE_COUNT) {
        return APP_ERR_PARAM;
    }
    s_driver = &s_drivers[type];
    s_phase = PHASE_RESET;
    s_sending = false;
    s_step = 0U;
    s_pause_ms = 0U;
    s_since_ms = now_ms;
    lcd_port_init();
    lcd_port_set_reset(true);
    return APP_OK;
}

static lcd_panel_state_t check_transfer(uint32_t now_ms)
{
    const lcd_port_state_t state = lcd_port_poll(now_ms);

    if (state == LCD_PORT_BUSY) {
        return LCD_PANEL_BUSY;
    }
    s_sending = false;
    if (state == LCD_PORT_FAILED) {
        s_phase = PHASE_FAILED;
        return LCD_PANEL_FAILED;
    }
    return LCD_PANEL_READY;
}

lcd_panel_state_t lcd_panel_process(uint32_t now_ms)
{
    switch (s_phase) {
    case PHASE_RESET:
        if (pause_is_over(RESET_PULSE_MS, now_ms)) {
            lcd_port_set_reset(false);
            s_phase = PHASE_WAIT;
            s_since_ms = now_ms;
        }
        return LCD_PANEL_STARTING;
    case PHASE_WAIT:
        if (pause_is_over(RESET_WAIT_MS, now_ms)) {
            s_phase = PHASE_SETUP;
        }
        return LCD_PANEL_STARTING;
    case PHASE_SETUP:
        next_step(now_ms);
        return LCD_PANEL_STARTING;
    case PHASE_READY:
        return check_transfer(now_ms);
    case PHASE_FAILED:
    default:
        return LCD_PANEL_FAILED;
    }
}

/* ---------- Drawing ---------- */

static bool area_is_valid(const lcd_area_t *area)
{
    return (area->width > 0U) && (area->height > 0U) &&
           (((uint32_t)area->x + area->width) <= LCD_PANEL_WIDTH) &&
           (((uint32_t)area->y + area->height) <= LCD_PANEL_HEIGHT);
}

app_error_t lcd_panel_draw(const lcd_area_t *area, const uint8_t *pixels, uint32_t now_ms)
{
    app_error_t result;

    if ((area == NULL) || (pixels == NULL) || !area_is_valid(area)) {
        return APP_ERR_PARAM;
    }
    if ((s_phase != PHASE_READY) || s_sending) {
        return APP_ERR_STATE;
    }

    result = s_driver->set_window(area);
    if (result == APP_OK) {
        result = lcd_port_send_pixels(
            pixels, (size_t)area->width * area->height * BYTES_PER_PIXEL, now_ms);
    }
    if (result != APP_OK) {
        s_phase = PHASE_FAILED;
        return APP_ERR_HAL;
    }
    s_sending = true;
    return APP_OK;
}

const char *lcd_panel_type_text(lcd_panel_type_t type)
{
    return ((uint32_t)type < (uint32_t)LCD_PANEL_TYPE_COUNT) ? s_drivers[type].name : "?";
}
