/**
 * @file  app_lab1.c
 * @brief Lab 1 application: button events -> LED effect, brightness and period.
 */
#include "app_lab1.h"

#include <stddef.h>

#include "app_timing.h"
#include "board_port.h"
#include "button.h"
#include "diag_log.h"
#include "rtt_term.h"
#include "uart_port.h"

#define DUTY_MAX           (100U)
#define LED4_ONLY_MASK     (0x8U)
#define STATUS_PERIOD_MS   (5000U)
#define DENSE_LOG_MS       (10U)
#define INTERVAL_NONE      (UINT32_MAX)

static button_t s_buttons[BOARD_BTN_COUNT];
static led_effect_t s_effect;
static app_lab1_status_t s_status;
static uint32_t s_last_ms;      /* Newest millisecond already processed. */
static uint32_t s_last_step_ms; /* Time of the newest LED step. */
static bool s_interval_valid;   /* False for the step in which the period changed. */
static bool s_duty_preview;     /* BTN1 is held: show LED4 steadily. */
static bool s_dense_log;
static periodic_t s_status_timer;
static periodic_t s_dense_timer;

static void show_leds(void)
{
    board_port_set_leds(s_duty_preview ? LED4_ONLY_MASK : led_effect_mask(&s_effect),
                        s_status.duty_percent);
}

static void restart_interval_stats(void)
{
    s_status.steps = 0U;
    s_status.interval_min = INTERVAL_NONE;
    s_status.interval_max = 0U;
    s_interval_valid = false;
}

static void log_status(void)
{
    const bool measured = (s_status.steps > 0U);

    diag_log("STAT", "mode=%s duty=%u%% period=%lums steps=%lu dt_min=%lu dt_max=%lu loop_max=%lums",
             led_effect_name(s_effect.id), (unsigned)s_status.duty_percent,
             (unsigned long)s_status.period_ms, (unsigned long)s_status.steps,
             (unsigned long)(measured ? s_status.interval_min : 0U),
             (unsigned long)s_status.interval_max, (unsigned long)s_status.max_loop_ms);
    diag_log("STAT", "btn1 edges=%lu presses=%lu | btn2 edges=%lu presses=%lu | log_drop=%lu",
             (unsigned long)s_buttons[BOARD_BTN1].raw_edges,
             (unsigned long)s_buttons[BOARD_BTN1].presses,
             (unsigned long)s_buttons[BOARD_BTN2].raw_edges,
             (unsigned long)s_buttons[BOARD_BTN2].presses, (unsigned long)diag_log_dropped());
}

/* ---------- Reactions to the buttons ---------- */

static void effect_changed(uint32_t now_ms)
{
    s_status.effect = s_effect.id;
    s_last_step_ms = now_ms; /* The first step gets its full length. */
    restart_interval_stats();
    show_leds();
    diag_log("MODE", "%u/%u %s", (unsigned)s_effect.id + 1U, (unsigned)LED_EFFECT_COUNT,
             led_effect_name(s_effect.id));
}

static void increase_duty(void)
{
    const uint8_t duty = s_status.duty_percent;

    s_status.duty_percent = (duty >= DUTY_MAX) ? 0U : (uint8_t)(duty + APP_LAB1_DUTY_STEP);
    s_duty_preview = true;
    show_leds();
    diag_log("PWM", "duty=%u%%", (unsigned)s_status.duty_percent);
}

static void set_period(uint32_t period_ms, const char *limit)
{
    if (period_ms == s_status.period_ms) {
        diag_log("BLINK", "period=%lums (%s)", (unsigned long)period_ms, limit);
        return;
    }
    s_status.period_ms = period_ms;
    restart_interval_stats();
    diag_log("BLINK", "period=%lums", (unsigned long)period_ms);
}

static void slower(void)
{
    set_period((s_status.period_ms < APP_LAB1_PERIOD_MAX_MS)
                   ? (s_status.period_ms + APP_LAB1_PERIOD_STEP_MS) : APP_LAB1_PERIOD_MAX_MS,
               "max");
}

static void faster(void)
{
    set_period((s_status.period_ms > APP_LAB1_PERIOD_MIN_MS)
                   ? (s_status.period_ms - APP_LAB1_PERIOD_STEP_MS) : APP_LAB1_PERIOD_MIN_MS,
               "min");
}

static void handle_btn1(button_event_t event, uint32_t now_ms)
{
    if (event == BUTTON_EVENT_SHORT) {
        led_effect_next(&s_effect);
        effect_changed(now_ms);
    } else if (event == BUTTON_EVENT_DOUBLE) {
        led_effect_previous(&s_effect);
        effect_changed(now_ms);
    } else if (event == BUTTON_EVENT_HOLD) {
        increase_duty();
    } else if (event == BUTTON_EVENT_HOLD_END) {
        s_duty_preview = false;
        show_leds();
    }
}

static void handle_btn2(button_event_t event)
{
    if (event == BUTTON_EVENT_SHORT) {
        slower();
    } else if ((event == BUTTON_EVENT_DOUBLE) || (event == BUTTON_EVENT_HOLD)) {
        faster();
    }
}

/* ---------- Periodic work ---------- */

static void sample_buttons(uint32_t now_ms)
{
    for (uint32_t i = 0U; i < (uint32_t)BOARD_BTN_COUNT; i++) {
        const button_event_t event =
            button_update(&s_buttons[i], board_port_is_pressed((board_button_t)i));

        if (event == BUTTON_EVENT_NONE) {
            continue;
        }
        diag_log("BTN", "BTN%lu %s", (unsigned long)(i + 1U), button_event_name(event));
        if (i == (uint32_t)BOARD_BTN1) {
            handle_btn1(event, now_ms);
        } else {
            handle_btn2(event);
        }
    }
}

static void update_leds(uint32_t now_ms)
{
    const uint32_t interval = (uint32_t)(now_ms - s_last_step_ms);

    if (interval < s_status.period_ms) {
        return;
    }
    s_last_step_ms = now_ms;

    if (s_interval_valid) {
        s_status.steps++;
        if (interval < s_status.interval_min) {
            s_status.interval_min = interval;
        }
        if (interval > s_status.interval_max) {
            s_status.interval_max = interval;
        }
    }
    s_interval_valid = true;
    led_effect_step(&s_effect);
    show_leds();
}

static void read_commands(void)
{
    uint8_t key;

    /* The terminal over the ST-Link takes the same keys as the UART. */
    while ((uart_port_read(&key) == APP_OK) || (rtt_term_read(&key) == APP_OK)) {
        if ((key == (uint8_t)'s') || (key == (uint8_t)'S')) {
            log_status();
        } else if ((key == (uint8_t)'l') || (key == (uint8_t)'L')) {
            s_dense_log = !s_dense_log;
            diag_log("LOG", "dense log %s", s_dense_log ? "ON" : "OFF");
        }
    }
}

static void write_logs(uint32_t now_ms)
{
    if (periodic_is_due(&s_status_timer, now_ms)) {
        log_status();
    }
    if (periodic_is_due(&s_dense_timer, now_ms) && s_dense_log) {
        diag_log("LOAD", "step=%u led=0x%X duty=%u%%", (unsigned)s_effect.step,
                 (unsigned)led_effect_mask(&s_effect), (unsigned)s_status.duty_percent);
    }
}

void app_lab1_init(uint32_t now_ms)
{
    static const char start_message[] = "\r\nLab1 is started!\r\n";

    for (uint32_t i = 0U; i < (uint32_t)BOARD_BTN_COUNT; i++) {
        button_init(&s_buttons[i]);
    }
    led_effect_select(&s_effect, LED_EFFECT_RUN);
    s_status = (app_lab1_status_t){
        .effect = LED_EFFECT_RUN,
        .duty_percent = APP_LAB1_DUTY_DEFAULT,
        .period_ms = APP_LAB1_PERIOD_DEFAULT_MS,
    };
    restart_interval_stats();
    s_last_ms = now_ms;
    s_last_step_ms = now_ms;
    s_duty_preview = false;
    s_dense_log = false;
    (void)periodic_init(&s_status_timer, STATUS_PERIOD_MS, now_ms);
    (void)periodic_init(&s_dense_timer, DENSE_LOG_MS, now_ms);

    (void)uart_port_write(start_message, sizeof(start_message) - 1U);
    (void)rtt_term_write(start_message, sizeof(start_message) - 1U);
    diag_log_set_time(now_ms);
    log_status();
    show_leds();
}

void app_lab1_process(uint32_t now_ms)
{
    const uint32_t elapsed = (uint32_t)(now_ms - s_last_ms);

    uart_port_poll();
    if (elapsed == 0U) {
        return; /* This millisecond is already done. */
    }
    s_last_ms = now_ms;
    if (elapsed > s_status.max_loop_ms) {
        s_status.max_loop_ms = elapsed;
    }

    diag_log_set_time(now_ms);
    sample_buttons(now_ms);
    update_leds(now_ms);
    read_commands();
    write_logs(now_ms);
}

void app_lab1_get_status(app_lab1_status_t *status)
{
    if (status != NULL) {
        *status = s_status;
    }
}
