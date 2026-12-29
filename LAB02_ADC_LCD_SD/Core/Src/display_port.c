/**
 * @file  display_port.c
 * @brief Content of the LCD: header, values of both channels, storage, graph.
 */
#include "display_port.h"

#include <stdio.h>

#include "app_timing.h"
#include "dwt_clock.h"
#include "lcd_config.h"
#include "lcd_graph.h"
#include "lcd_panel.h"
#include "lcd_port.h"
#include "lcd_text.h"
#include "perf.h"

#define VALUES_PERIOD_MS (200U)
#define LINE_SIZE        (48U) /* Longer than a row; lcd_text cuts off the rest. */

typedef enum { ROW_HEADER = 0, ROW_COLUMNS, ROW_CH0, ROW_CH1, ROW_STORAGE } row_t;

static periodic_t s_values_timer;
static bool s_ready;
static bool s_failed;
static bool s_updating;          /* New values are not completely drawn yet. */
static uint32_t s_update_cycles; /* When they were given. */

static void show(row_t row, lcd_text_style_t style, const char *text)
{
    (void)lcd_text_set_row((uint32_t)row, style, text); /* Only constant rows and styles. */
}

app_error_t display_port_init(uint32_t now_ms)
{
    s_ready = false;
    s_failed = false;
    s_updating = false;
    lcd_text_init();
    lcd_graph_init();
    show(ROW_HEADER, LCD_TEXT_TITLE, "LAB2 ADC  Fs=50Hz  START");
    show(ROW_COLUMNS, LCD_TEXT_DIM, "     raw  avg  mV    state");
    (void)periodic_init(&s_values_timer, VALUES_PERIOD_MS, now_ms);
    return lcd_panel_init(LCD_CONFIG_PANEL, now_ms);
}

static void show_channel(row_t row, lcd_text_style_t style, const char *name,
                         const record_channel_t *channel)
{
    char line[LINE_SIZE];

    (void)snprintf(line, sizeof(line), "%s %4u %4u %4u  %s", name, (unsigned)channel->raw,
                   (unsigned)channel->average, (unsigned)channel->millivolts,
                   signal_level_name(channel->level));
    show(row, style, line);
}

void display_port_show_record(const record_t *record, uint32_t now_ms)
{
    if ((record == NULL) || s_failed) {
        return;
    }
    lcd_graph_add(record->channel[0].millivolts, record->channel[1].millivolts);
    if (periodic_is_due(&s_values_timer, now_ms)) {
        show_channel(ROW_CH0, LCD_TEXT_GOOD, "CH0", &record->channel[0]);
        show_channel(ROW_CH1, LCD_TEXT_BAD, "CH1", &record->channel[1]);
    }
    if (!s_updating) {
        s_updating = true;
        s_update_cycles = dwt_clock_cycles();
    }
}

void display_port_show_status(const storage_status_t *storage, uint32_t qdrop, uint32_t adc_errors)
{
    char line[LINE_SIZE];

    if (storage == NULL) {
        return;
    }
    if (adc_errors > 0U) {
        show(ROW_HEADER, LCD_TEXT_WARNING, "LAB2 ADC  Fs=50Hz  ADC ERR");
    } else if (qdrop > 0U) {
        show(ROW_HEADER, LCD_TEXT_WARNING, "LAB2 ADC  Fs=50Hz  DROP");
    } else {
        show(ROW_HEADER, LCD_TEXT_TITLE, "LAB2 ADC  Fs=50Hz  RUN");
    }

    switch (storage->state) {
    case STORAGE_OK:
        (void)snprintf(line, sizeof(line), "SD OK        qdrop=%lu", (unsigned long)qdrop);
        show(ROW_STORAGE, LCD_TEXT_NORMAL, line);
        break;
    case STORAGE_STOPPED:
        (void)snprintf(line, sizeof(line), "SD STOP      qdrop=%lu", (unsigned long)qdrop);
        show(ROW_STORAGE, LCD_TEXT_DIM, line);
        break;
    default:
        (void)snprintf(line, sizeof(line), "SD ERR %-2u    qdrop=%lu", (unsigned)storage->code,
                       (unsigned long)qdrop);
        show(ROW_STORAGE, LCD_TEXT_WARNING, line);
        break;
    }
}

/* Text first, then the graph. When the panel is READY, no buffer is in use. */
static lcd_panel_state_t draw_step(uint32_t now_ms)
{
    const bool text_done = lcd_text_is_drawn();
    lcd_panel_state_t state;

    if (!text_done) {
        return lcd_text_process(now_ms);
    }
    state = lcd_panel_process(now_ms);
    if (state == LCD_PANEL_READY) {
        (void)lcd_graph_draw_next(now_ms);
    }
    return state;
}

void display_port_process(uint32_t now_ms)
{
    const uint32_t start = dwt_clock_cycles();
    lcd_panel_state_t state;

    if (s_failed) {
        return;
    }
    state = draw_step(now_ms);
    perf_add(PERF_LCD_STEP, dwt_clock_cycles() - start);

    if (state == LCD_PANEL_FAILED) {
        s_failed = true;
        lcd_port_set_backlight(false);
        return;
    }
    if ((state != LCD_PANEL_READY) || !lcd_text_is_drawn() || !lcd_graph_is_drawn()) {
        return;
    }
    if (!s_ready) {
        s_ready = true;
        s_updating = false; /* The first picture is not a normal update. */
        lcd_port_set_backlight(true);
    }
    if (s_updating) {
        s_updating = false;
        perf_add(PERF_LCD_UPDATE, dwt_clock_cycles() - s_update_cycles);
    }
}

bool display_port_is_ready(void)
{
    return s_ready;
}

bool display_port_has_failed(void)
{
    return s_failed;
}
