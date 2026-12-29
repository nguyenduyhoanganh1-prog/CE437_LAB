/**
 * @file  display.c
 * @brief Content of the LCD: ADC, F002, security state and CanTp progress.
 */
#include "display.h"

#include <stdbool.h>
#include <stdio.h>

#include "app_timing.h"
#include "bus_monitor.h"
#include "diag_link.h"
#include "diag_log.h"
#include "did_adc.h"
#include "ecu_app.h"
#include "lcd_config.h"
#include "lcd_panel.h"
#include "lcd_port.h"
#include "lcd_text.h"
#include "tester_app.h"

#define REFRESH_PERIOD_MS (50U)
#define MS_PER_SECOND     (1000U)
#define LINE_SIZE         (32U) /* Longer than a row; snprintf() cuts off the rest. */

typedef enum {
    ROW_TITLE = 0,
    ROW_BUS,
    ROW_ADC_HEAD = 3, /* Row 2 is empty. */
    ROW_ADC_VALUE,
    ROW_ADC_LEVEL,
    ROW_CONFIG_HEAD,
    ROW_CONFIG,
    ROW_SECURITY_HEAD,
    ROW_SECURITY,
    ROW_LOCKOUT,
    ROW_TP_HEAD,
    ROW_TP_STATE,
    ROW_TP_BAR,
    ROW_AUTO,
    ROW_COUNT
} row_t;

_Static_assert((uint32_t)ROW_COUNT <= LCD_TEXT_ROWS, "The layout does not fit on the screen");

static periodic_t s_refresh;
static bool s_lit;    /* The first complete picture has been shown. */
static bool s_failed; /* SPI error: the display stays off, the rest goes on. */

static void show(row_t row, lcd_text_style_t style, const char *text)
{
    (void)lcd_text_set_row((uint32_t)row, style, text); /* Only constant rows and styles. */
}

static void show_headings(void)
{
    show(ROW_TITLE, LCD_TEXT_TITLE, "LAB04 UDS / CAN-TP");
    show(ROW_ADC_HEAD, LCD_TEXT_DIM, "ADC  (DID F001)");
    show(ROW_CONFIG_HEAD, LCD_TEXT_DIM, "CONFIG  (DID F002)");
    show(ROW_SECURITY_HEAD, LCD_TEXT_DIM, "ECU SECURITY");
    show(ROW_TP_HEAD, LCD_TEXT_DIM, "CAN-TP TRANSFER");
}

static void show_bus(void)
{
    const bool faulty = bus_monitor_is_faulty();

    show(ROW_BUS, faulty ? LCD_TEXT_BAD : LCD_TEXT_GOOD,
         faulty ? "CAN 500k  BUS FAULT" : "CAN 500k  BUS OK");
    show(ROW_AUTO, LCD_TEXT_DIM, tester_app_is_auto() ? "AUTO READ ON" : "AUTO READ OFF");
}

static void show_adc(void)
{
    did_adc_t value;
    char line[LINE_SIZE];

    if (tester_app_get_adc(&value) != APP_OK) {
        show(ROW_ADC_VALUE, LCD_TEXT_WARNING, "no data");
        show(ROW_ADC_LEVEL, LCD_TEXT_NORMAL, "");
        return;
    }
    (void)snprintf(line, sizeof(line), "raw %-4u  %4u mV", (unsigned int)value.raw,
                   (unsigned int)value.millivolts);
    show(ROW_ADC_VALUE, LCD_TEXT_NORMAL, line);
    (void)snprintf(line, sizeof(line), "level %s", did_adc_level_text(value.level));
    show(ROW_ADC_LEVEL, (value.level == DID_ADC_OK) ? LCD_TEXT_GOOD : LCD_TEXT_BAD, line);
}

static void show_config(const uint8_t config[DIAG_DID_CONFIG_SIZE])
{
    char line[LINE_SIZE];

    (void)snprintf(line, sizeof(line), "%02X %02X | %02X %02X | %02X %02X", (unsigned int)config[0],
                   (unsigned int)config[1], (unsigned int)config[2], (unsigned int)config[3],
                   (unsigned int)config[4], (unsigned int)config[5]);
    show(ROW_CONFIG, LCD_TEXT_NORMAL, line);
}

static void show_security(const ecu_app_status_t *ecu)
{
    char line[LINE_SIZE] = "";

    switch (ecu->security) {
    case SEC_UNLOCKED:
        show(ROW_SECURITY, LCD_TEXT_GOOD, "UNLOCKED");
        break;
    case SEC_WAIT_KEY:
        show(ROW_SECURITY, LCD_TEXT_WARNING, "WAIT KEY");
        break;
    case SEC_LOCKED:
    default:
        show(ROW_SECURITY, LCD_TEXT_BAD, "LOCKED");
        break;
    }
    if (ecu->lockout_left_ms > 0U) {
        (void)snprintf(line, sizeof(line), "lockout %lu s",
                       (unsigned long)((ecu->lockout_left_ms + MS_PER_SECOND - 1U) / MS_PER_SECOND));
    }
    show(ROW_LOCKOUT, LCD_TEXT_WARNING, line);
}

static void show_bar(lcd_text_style_t style, uint32_t done, uint32_t total)
{
    char bar[LCD_TEXT_COLUMNS + 1U];
    uint32_t filled = 0U;

    if (total > 0U) {
        filled = (LCD_TEXT_COLUMNS * done) / total;
    }
    for (uint32_t i = 0U; i < LCD_TEXT_COLUMNS; i++) {
        bar[i] = (i < filled) ? LCD_TEXT_BLOCK : '-';
    }
    bar[LCD_TEXT_COLUMNS] = '\0';
    show(ROW_TP_BAR, style, bar);
}

static void show_transport(void)
{
    const diag_link_progress_t progress = diag_link_get_progress();
    lcd_text_style_t style = LCD_TEXT_WARNING;
    const char *state = "";
    char line[LINE_SIZE];

    switch (progress.state) {
    case DIAG_LINK_TP_RUNNING:
        break;
    case DIAG_LINK_TP_DONE:
        style = LCD_TEXT_GOOD;
        state = "DONE";
        break;
    case DIAG_LINK_TP_FAILED:
        style = LCD_TEXT_BAD;
        state = "FAILED";
        break;
    case DIAG_LINK_TP_NONE:
    default:
        show(ROW_TP_STATE, LCD_TEXT_DIM, "idle");
        show_bar(LCD_TEXT_DIM, 0U, 0U);
        return;
    }
    (void)snprintf(line, sizeof(line), "%u/%u bytes %s", (unsigned int)progress.done,
                   (unsigned int)progress.length, state);
    show(ROW_TP_STATE, style, line);
    show_bar(style, progress.done, progress.length);
}

static void refresh(uint32_t now_ms)
{
    const ecu_app_status_t ecu = ecu_app_get_status(now_ms);

    show_bus();
    show_adc();
    show_config(ecu.config);
    show_security(&ecu);
    show_transport();
}

app_error_t display_init(uint32_t now_ms)
{
    s_lit = false;
    s_failed = true; /* Until the panel is started, display_process() does nothing. */
    lcd_text_init();
    show_headings();
    refresh(now_ms);
    if ((periodic_init(&s_refresh, REFRESH_PERIOD_MS, now_ms) != APP_OK) ||
        (lcd_panel_init(LCD_CONFIG_PANEL, now_ms) != APP_OK)) {
        return APP_ERR_PARAM;
    }
    s_failed = false;
    return APP_OK;
}

void display_process(uint32_t now_ms)
{
    if (s_failed) {
        return;
    }
    if (periodic_is_due(&s_refresh, now_ms)) {
        refresh(now_ms);
    }
    if (lcd_text_process(now_ms) == LCD_PANEL_FAILED) {
        s_failed = true;
        lcd_port_set_backlight(false);
        diag_log("LCD", "SPI error, display switched off");
        return;
    }
    if (!s_lit && lcd_text_is_drawn()) {
        s_lit = true;
        lcd_port_set_backlight(true);
        /* The SPI has no answer line, so this does not prove that a panel is there. */
        diag_log("LCD", "%s start-up sent, first picture drawn",
                 lcd_panel_type_text(LCD_CONFIG_PANEL));
    }
}
