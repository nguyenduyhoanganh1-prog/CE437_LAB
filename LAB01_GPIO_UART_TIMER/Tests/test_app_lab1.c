/**
 * @file  test_app_lab1.c
 * @brief Host tests of the application: tests 1..7 of the lab sheet, simulated.
 */
#include <stdbool.h>
#include <string.h>

#include "app_lab1.h"
#include "board_port.h"
#include "check.h"
#include "rtt_term.h"
#include "uart_port.h"

#define TEXT_SIZE (200000U)

static uint32_t s_now;
static bool s_pressed[BOARD_BTN_COUNT];
static uint8_t s_mask;
static uint8_t s_duty;
static char s_text[TEXT_SIZE];
static size_t s_length;
static const char *s_keys = "";
static const char *s_rtt_keys = ""; /* Typed in the terminal over the ST-Link. */

/* ---------- Fake hardware ---------- */

bool board_port_is_pressed(board_button_t button) { return s_pressed[button]; }

void board_port_set_leds(uint8_t mask, uint8_t duty_percent)
{
    s_mask = mask;
    s_duty = duty_percent;
}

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

void uart_port_poll(void) {}

app_error_t rtt_term_write(const char *text, size_t length)
{
    (void)text;
    (void)length;
    return APP_OK;
}

app_error_t rtt_term_read(uint8_t *byte)
{
    if (*s_rtt_keys == '\0') {
        return APP_ERR_EMPTY;
    }
    *byte = (uint8_t)*s_rtt_keys++;
    return APP_OK;
}

/* ---------- Helpers ---------- */

static void run_ms(uint32_t ms)
{
    for (uint32_t i = 0U; i < ms; i++) {
        s_now++;
        app_lab1_process(s_now);
        app_lab1_process(s_now); /* The loop is faster than the tick. */
    }
}

static void press(board_button_t button, uint32_t ms, uint32_t pause_ms)
{
    s_pressed[button] = true;
    run_ms(ms);
    s_pressed[button] = false;
    run_ms(pause_ms);
}

static app_lab1_status_t status(void)
{
    app_lab1_status_t result;

    app_lab1_get_status(&result);
    return result;
}

static void start(uint32_t now_ms)
{
    s_now = now_ms;
    s_length = 0U;
    s_text[0] = '\0';
    s_pressed[0] = false;
    s_pressed[1] = false;
    app_lab1_init(s_now);
}

/* ---------- Tests, numbered as in the lab sheet ---------- */

static void test_1_reset(void)
{
    start(0U);
    CHECK(strstr(s_text, "Lab1 is started!\r\n") != NULL);
    CHECK(s_mask == 0x1U);
    CHECK(status().effect == LED_EFFECT_RUN);
    CHECK(status().duty_percent == 50U);
    CHECK(status().period_ms == 500U);
}

static void test_2_short_btn1(void)
{
    start(0U);
    for (uint32_t i = 1U; i <= 5U; i++) {
        press(BOARD_BTN1, 80U, 400U);
        CHECK((uint32_t)status().effect == (i % 4U));
    }
    press(BOARD_BTN1, 80U, 100U); /* Double click: back again. */
    press(BOARD_BTN1, 80U, 400U);
    CHECK(status().effect == LED_EFFECT_RUN);
    CHECK(status().duty_percent == 50U);
    CHECK(status().period_ms == 500U);
}

static void test_3_hold_btn1(void)
{
    start(0U);
    s_pressed[BOARD_BTN1] = true;
    run_ms(530U);
    for (uint32_t duty = 60U; duty <= 100U; duty += 10U) {
        CHECK(status().duty_percent == duty);
        CHECK(s_mask == 0x8U); /* LED4 shows the new brightness. */
        CHECK(s_duty == duty);
        run_ms(200U);
    }
    CHECK(status().duty_percent == 0U);
    run_ms(200U);
    CHECK(status().duty_percent == 10U);
    s_pressed[BOARD_BTN1] = false;
    run_ms(600U);
    CHECK(status().effect == LED_EFFECT_RUN);
    CHECK(status().duty_percent == 10U);
}

static void test_4_short_btn2(void)
{
    start(0U);
    for (uint32_t i = 0U; i < 20U; i++) {
        press(BOARD_BTN2, 80U, 400U);
    }
    CHECK(status().period_ms == 2000U);
    CHECK(strstr(s_text, "period=2000ms (max)") != NULL);
}

static void test_5_hold_btn2(void)
{
    start(0U);
    s_pressed[BOARD_BTN2] = true;
    run_ms(530U);
    CHECK(status().period_ms == 400U);
    run_ms(200U);
    CHECK(status().period_ms == 300U);
    run_ms(2000U);
    CHECK(status().period_ms == 100U);
    CHECK(strstr(s_text, "period=100ms (min)") != NULL);
    s_pressed[BOARD_BTN2] = false;
    run_ms(500U);
    press(BOARD_BTN2, 80U, 400U);
    CHECK(status().period_ms == 200U);
}

static void test_6_bounce(void)
{
    start(0U);
    for (uint32_t i = 0U; i < 200U; i++) { /* 1 kHz chatter for 200 ms. */
        s_pressed[BOARD_BTN1] = !s_pressed[BOARD_BTN1];
        run_ms(1U);
    }
    s_pressed[BOARD_BTN1] = false;
    run_ms(1000U);
    CHECK(status().effect == LED_EFFECT_RUN);
    CHECK(strstr(s_text, "[BTN]") == NULL);
}

static void test_7_dense_log(void)
{
    start(UINT32_MAX - 3000U); /* The tick counter wraps during this test. */
    s_keys = "ls";
    run_ms(8010U);
    CHECK(strstr(s_text, "dense log ON") != NULL);
    CHECK(strstr(s_text, "[LOAD]") != NULL);
    CHECK(status().steps == 15U);
    CHECK(status().interval_min == 500U);
    CHECK(status().interval_max == 500U);
    CHECK(status().max_loop_ms == 1U);
    press(BOARD_BTN1, 80U, 400U);
    CHECK(status().effect == LED_EFFECT_BOUNCE);
}

/* Changing the period must not spoil the measurement of the LED rhythm. */
static void test_interval_after_change(void)
{
    start(0U);
    run_ms(450U);
    press(BOARD_BTN2, 80U, 3000U);
    CHECK(status().period_ms == 600U);
    CHECK(status().interval_min == 600U);
    CHECK(status().interval_max == 600U);
}

static void test_keys_work_over_the_st_link(void)
{
    app_lab1_init(s_now);
    s_length = 0U;
    s_rtt_keys = "l\r\n";
    run_ms(50U);
    CHECK(strstr(s_text, "[LOG] dense log ON") != NULL);
    s_rtt_keys = "ls";
    run_ms(5U);
    CHECK(strstr(s_text, "[LOG] dense log OFF") != NULL);
    CHECK(strstr(s_text, "[STAT] mode=") != NULL);
}

int main(void)
{
    test_1_reset();
    test_2_short_btn1();
    test_3_hold_btn1();
    test_4_short_btn2();
    test_5_hold_btn2();
    test_6_bounce();
    test_7_dense_log();
    test_interval_after_change();
    app_lab1_get_status(NULL);
    test_keys_work_over_the_st_link();
    return check_report();
}
