/**
 * @file  test_lab2.c
 * @brief Host tests of the whole application: T1..T8 of the lab sheet, simulated.
 *
 * Real: queue, filter, application, console, display, graph, FatFs. Simulated:
 * ADC interrupt, SPI (the pixels go to a picture in memory), UART, clock, card.
 * With an argument the picture is written to that file (PPM).
 */
#include <stdio.h>
#include <string.h>

#include "adc_port.h"
#include "check.h"
#include "console.h"
#include "diag_log.h"
#include "display_port.h"
#include "lab2_app.h"
#include "lcd_graph.h"
#include "lcd_panel.h"
#include "lcd_port.h"
#include "ram_disk.h"
#include "rtt_term.h"
#include "sample_queue.h"
#include "storage_port.h"
#include "uart_port.h"

#define TEXT_SIZE     (400000U)
#define CYCLES_PER_US (168U)
#define BLOCK_MS      (160U)
#define LOOPS_PER_MS  (20U) /* 49 us per loop were measured on the board. */
#define CYCLES_PER_PIXEL_BYTE (128U) /* 8 bits at 10.5 Mbit/s. */
#define COLOUR_GREEN  (0x07E0U)
#define COLOUR_RED    (0xF800U)

static uint64_t s_cycles;
static uint32_t s_next_block_ms;
static uint16_t s_raw[SAMPLE_CHANNELS];
static uint32_t s_adc_errors;
static char s_text[TEXT_SIZE];
static size_t s_length;
static const char *s_keys = "";
static uint16_t s_glass[LCD_PANEL_HEIGHT][LCD_PANEL_WIDTH];
static bool s_backlight;
static bool s_spi_fails;
static bool s_dma_busy;
static uint64_t s_dma_end_cycles;
static uint32_t s_dma_since_ms; /* As given by the caller, like in lcd_port.c. */

/* ---------- Simulated hardware ---------- */

static uint32_t now(void) { return (uint32_t)(s_cycles / (CYCLES_PER_US * 1000U)); }

/* The ADC interrupt comes on time even while the main loop is busy. */
static void run_interrupts(void)
{
    while ((int32_t)(now() - s_next_block_ms) >= 0) {
        uint16_t samples[SAMPLE_BLOCK_FRAMES * SAMPLE_CHANNELS];

        for (uint32_t i = 0U; i < (SAMPLE_BLOCK_FRAMES * SAMPLE_CHANNELS); i++) {
            samples[i] = s_raw[i % SAMPLE_CHANNELS];
        }
        (void)sample_queue_push(samples, s_next_block_ms);
        s_next_block_ms += BLOCK_MS;
    }
}

uint32_t dwt_clock_cycles(void)
{
    s_cycles += 50U;
    run_interrupts();
    return (uint32_t)s_cycles;
}

uint32_t dwt_clock_cycles_per_us(void) { return CYCLES_PER_US; }
uint32_t adc_port_errors(void) { return s_adc_errors; }

app_error_t uart_port_write(const char *text, size_t length)
{
    if ((s_length + length) < TEXT_SIZE) {
        (void)memcpy(&s_text[s_length], text, length);
        s_length += length;
        s_text[s_length] = '\0';
    }
    return APP_OK;
}

app_error_t uart_port_read(uint8_t *byte)
{
    if (*s_keys == '\0') {
        return APP_ERR_EMPTY;
    }
    *byte = (uint8_t)*s_keys++;
    return APP_OK;
}

app_error_t rtt_term_write(const char *text, size_t length) { (void)text; (void)length; return APP_OK; }
app_error_t rtt_term_read(uint8_t *byte) { (void)byte; return APP_ERR_EMPTY; }

/* The panel driver is real, so the ST7789 commands are decoded here. */
static uint16_t s_x0, s_x1, s_y0, s_y1;

void lcd_port_init(void) { s_backlight = false; s_dma_busy = false; }
void lcd_port_set_reset(bool active) { (void)active; }
void lcd_port_set_backlight(bool on) { s_backlight = on; }

app_error_t lcd_port_write(uint8_t command, const uint8_t *data, size_t length)
{
    if ((command == 0x2AU) && (length == 4U)) {
        s_x0 = (uint16_t)((data[0] << 8) | data[1]);
        s_x1 = (uint16_t)((data[2] << 8) | data[3]);
    } else if ((command == 0x2BU) && (length == 4U)) {
        s_y0 = (uint16_t)((data[0] << 8) | data[1]);
        s_y1 = (uint16_t)((data[2] << 8) | data[3]);
    }
    return s_spi_fails ? APP_ERR_HAL : APP_OK;
}

app_error_t lcd_port_send_pixels(const uint8_t *pixels, size_t length, uint32_t now_ms)
{
    CHECK(!s_dma_busy);
    s_dma_busy = true;
    s_dma_end_cycles = s_cycles + ((uint64_t)length * CYCLES_PER_PIXEL_BYTE);
    s_dma_since_ms = now_ms;
    CHECK(length == ((size_t)(s_x1 - s_x0 + 1U) * (size_t)(s_y1 - s_y0 + 1U) * 2U));
    for (uint16_t y = s_y0; y <= s_y1; y++) {
        for (uint16_t x = s_x0; x <= s_x1; x++) {
            s_glass[y][x] = (uint16_t)((pixels[0] << 8) | pixels[1]);
            pixels += 2;
        }
    }
    return APP_OK;
}

/* The same decision as in lcd_port.c. */
lcd_port_state_t lcd_port_poll(uint32_t now_ms)
{
    if (!s_dma_busy || (s_cycles >= s_dma_end_cycles)) {
        s_dma_busy = false;
        return LCD_PORT_IDLE;
    }
    if ((uint32_t)(now_ms - s_dma_since_ms) < LCD_PORT_DMA_TIMEOUT_MS) {
        return LCD_PORT_BUSY;
    }
    s_dma_busy = false;
    return LCD_PORT_FAILED;
}

/* ---------- Helpers ---------- */

static void run_ms(uint32_t ms)
{
    const uint32_t start = now();

    while ((uint32_t)(now() - start) < ms) {
        const uint32_t now_ms = now();

        diag_log_set_time(now_ms);
        storage_port_process(now_ms);
        lab2_app_process(now_ms);
        display_port_process(now()); /* A new time, as in main.c. */
        console_process();
        s_cycles += (CYCLES_PER_US * 1000U) / LOOPS_PER_MS;
        run_interrupts();
    }
}

static void start(bool card)
{
    s_cycles = 0U;
    s_next_block_ms = BLOCK_MS;
    s_length = 0U;
    s_text[0] = '\0';
    s_raw[0] = 2048U;
    s_raw[1] = 820U;
    s_adc_errors = 0U;
    s_spi_fails = false;
    ram_disk_present = true;
    ram_disk_format();
    ram_disk_present = card;
    sample_queue_init();
    console_init();
    lab2_app_init(0U);
    CHECK(display_port_init(0U) == APP_OK);
    CHECK(storage_port_init(&ram_disk_driver, 0U) == APP_OK);
}

static record_t record(void)
{
    record_t result = {0};

    CHECK(lab2_app_get_record(&result));
    return result;
}

static storage_status_t storage(void)
{
    storage_status_t result;

    storage_port_get_status(&result);
    return result;
}

static bool logged(const char *text) { return strstr(s_text, text) != NULL; }

static uint32_t count_colour(uint16_t colour, uint32_t top, uint32_t bottom)
{
    uint32_t count = 0U;

    for (uint32_t y = top; y < bottom; y++) {
        for (uint32_t x = 0U; x < LCD_PANEL_WIDTH; x++) {
            count += (s_glass[y][x] == colour) ? 1U : 0U;
        }
    }
    return count;
}

static void save_picture(const char *name)
{
    FILE *file = fopen(name, "wb");

    if (file == NULL) {
        return;
    }
    (void)fprintf(file, "P6 %u %u 255\n", LCD_PANEL_WIDTH, LCD_PANEL_HEIGHT);
    for (uint32_t y = 0U; y < LCD_PANEL_HEIGHT; y++) {
        for (uint32_t x = 0U; x < LCD_PANEL_WIDTH; x++) {
            const uint16_t c = s_glass[y][x];

            (void)fputc((c >> 11) * 255 / 31, file);
            (void)fputc(((c >> 5) & 63) * 255 / 63, file);
            (void)fputc((c & 31) * 255 / 31, file);
        }
    }
    (void)fclose(file);
}

/* ---------- Tests, numbered as in the lab sheet ---------- */

static void test_t1_t2_levels(void)
{
    static const uint16_t raws[3] = {200U, 2048U, 4000U};
    static const signal_level_t levels[3] = {SIGNAL_LOW, SIGNAL_OK, SIGNAL_HIGH};

    start(true);
    for (uint32_t i = 0U; i < 3U; i++) {
        s_raw[0] = raws[i];
        run_ms(1000U);
        CHECK(record().channel[0].raw == raws[i]);
        CHECK(record().channel[0].average == raws[i]);
        CHECK(record().channel[0].level == levels[i]);
        CHECK(record().channel[1].raw == 820U); /* T2: the other channel stays. */
        CHECK(record().channel[1].millivolts == 661U);
    }
    CHECK(logged("[LEVEL] ch0 OK -> LOW"));
    CHECK(logged("[LEVEL] ch0 OK -> HIGH"));
    CHECK(logged("[LCD] init OK | graph=160 points"));
    CHECK(logged("[SD] mount OK | file=0:/ADC_LOG.CSV"));
    CHECK(s_backlight);
}

static void test_t3_average_lags(void)
{
    start(true);
    run_ms(1000U);
    s_raw[0] = 4000U;
    run_ms(BLOCK_MS + 10U); /* The first block with new values. */
    CHECK(record().channel[0].raw == 4000U);
    CHECK(record().channel[0].average < 4000U);
    run_ms(500U);
    CHECK(record().channel[0].average == 4000U);
}

static void test_t5_no_card(void)
{
    const uint32_t rows_top = LCD_GRAPH_TOP;

    start(false);
    run_ms(12000U);
    CHECK(logged("[SD] ERR mount | FatFs code=3 NOT_READY"));
    CHECK(logged("[STAT] sd=ERR rows=0 qdrop=0 adc_err=0"));
    CHECK(record().t_ms > 11000U); /* The measurement goes on. */
    CHECK(count_colour(COLOUR_GREEN, rows_top, LCD_PANEL_HEIGHT) > 100U);
    ram_disk_present = true; /* Inserted later: found by the next attempt. */
    run_ms(10000U);
    CHECK(storage().state == STORAGE_OK);
}

/* T4, T6, T7: one minute, then the file is compared with the log. */
static void test_t6_one_minute(const char *picture)
{
    static FATFS volume;
    static char csv[60000];
    FIL file;
    UINT length = 0U;
    uint32_t lines = 0U;
    const char *line;
    unsigned long t_ms = 0U;
    unsigned long before = 0U;

    start(true);
    for (uint32_t i = 0U; i < 60U; i++) { /* Triangle on CH0, steps on CH1. */
        s_raw[0] = (uint16_t)(((i % 20U) < 10U) ? ((i % 20U) * 400U) : ((20U - (i % 20U)) * 400U));
        s_raw[1] = ((i % 14U) < 7U) ? 1200U : 2600U;
        run_ms(1000U);
    }
    if (picture != NULL) {
        save_picture(picture);
    }
    CHECK(sample_queue_dropped() == 0U);
    CHECK(logged("qdrop=0"));
    s_keys = "STOP\r\n";
    run_ms(10U);
    CHECK(logged("[SD] stopped"));

    CHECK(f_mount(&volume, "0:/", 1U) == FR_OK);
    CHECK(f_open(&file, STORAGE_FILE_NAME, FA_READ) == FR_OK);
    CHECK(f_read(&file, csv, sizeof(csv) - 1U, &length) == FR_OK);
    (void)f_mount(NULL, "0:/", 0U);
    line = strchr(csv, '\n');
    CHECK(line != NULL);
    for (line = line + 1; *line != '\0'; line = strchr(line, '\n') + 1) {
        CHECK(sscanf(line, "%lu,", &t_ms) == 1);
        CHECK((lines == 0U) || (t_ms == (before + 100U))); /* Exactly 10 rows per second. */
        before = t_ms;
        lines++;
    }
    CHECK((lines >= 595U) && (lines <= 600U));
    CHECK(lines == storage().rows);
}

/* A slow pass of the main loop followed by a fast one: seen on the board with LOAD 50. */
static void test_slow_loop_keeps_lcd(void)
{
    start(true);
    run_ms(2000U);
    s_keys = "LOAD 50\r";
    run_ms(10000U);
    CHECK(sample_queue_dropped() == 0U);
    CHECK(!display_port_has_failed());
    CHECK(s_backlight);
}

static void test_t8_overload(void)
{
    start(true);
    s_keys = "LOAD 150\r";
    run_ms(20000U);
    CHECK(sample_queue_dropped() > 0U);
    CHECK(sample_queue_high_water() == SAMPLE_QUEUE_BLOCKS);
    CHECK(logged("[WARN] queue full"));
    CHECK(!display_port_has_failed()); /* A slow loop is not a broken LCD. */
    s_keys = "LOAD 0\r";
    run_ms(2000U);
    s_length = 0U;
    run_ms(6000U);
    CHECK(!logged("[WARN]")); /* Back to normal. */
}

static void test_hysteresis(void)
{
    static const char *const commands[2] = {"HYST 0\r", "HYST 50\r"};
    uint32_t changes[2];

    for (uint32_t run = 0U; run < 2U; run++) {
        start(true);
        s_keys = commands[run];
        for (uint32_t i = 0U; i < 40U; i++) { /* 500 mV +- 8 mV. */
            s_raw[0] = ((i % 2U) == 0U) ? 610U : 631U;
            run_ms(400U);
        }
        changes[run] = 0U;
        for (const char *p = strstr(s_text, "[LEVEL]"); p != NULL; p = strstr(p + 1, "[LEVEL]")) {
            changes[run]++;
        }
    }
    CHECK(changes[0] > 20U);
    CHECK(changes[1] == 1U);
}

static void test_console(void)
{
    start(true);
    s_keys = "HELP\rstatus\rPERF\rPERF CLR\rN 16\rN 5\rHYST 500\rTRACE 1\rTRACE 2\rSYNC 1\r"
             "LOAD 501\rLOAD -1\rLOAD 1x\rLOADS 1\rABX\b\rthis line is much too long for it\r\n";
    run_ms(1000U);
    CHECK(logged("[HELP]"));
    CHECK(logged("[STAT] sd="));
    CHECK(logged("[PERF] main_loop"));
    CHECK(logged("[CMD] N 16: OK"));
    CHECK(logged("[CMD] N 5: bad value"));
    CHECK(logged("[CMD] HYST 500: bad value"));
    CHECK(logged("[CMD] TRACE 1: OK"));
    CHECK(logged("[CMD] TRACE 2: bad value"));
    CHECK(logged("[CMD] LOAD 501: bad value"));
    CHECK(logged("[CMD] unknown command"));
    CHECK(logged("[CMD] line too long"));
    CHECK(logged("[TRACE] "));
    CHECK(storage().sync_rows == 1U);
}

static void test_lcd_failure(void)
{
    start(true);
    run_ms(2000U);
    s_spi_fails = true;
    run_ms(2000U);
    CHECK(display_port_has_failed());
    CHECK(logged("[LCD] ERR SPI")); /* Also after a good start. */
    CHECK(record().t_ms > 3500U); /* ADC and card go on. */
    CHECK(storage().state == STORAGE_OK);
}

static void test_graph_rows(void)
{
    CHECK(lcd_graph_row(0U) == (LCD_GRAPH_HEIGHT - 1U));
    CHECK(lcd_graph_row(3300U) == 0U);
    CHECK(lcd_graph_row(4000U) == 0U);
    CHECK(lcd_graph_row(1650U) < lcd_graph_row(1000U)); /* Larger values are higher up. */
    CHECK(count_colour(COLOUR_RED, LCD_GRAPH_TOP, LCD_PANEL_HEIGHT) > 100U);
}

int main(int argc, char **argv)
{
    test_t1_t2_levels();
    test_t3_average_lags();
    test_t5_no_card();
    test_t6_one_minute((argc > 1) ? argv[1] : NULL);
    test_graph_rows();
    test_slow_loop_keeps_lcd();
    test_t8_overload();
    test_hysteresis();
    test_console();
    test_lcd_failure();
    return check_report();
}
