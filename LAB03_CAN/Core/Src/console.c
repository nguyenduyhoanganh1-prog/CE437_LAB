/**
 * @file  console.c
 * @brief UART console: executes commands and writes the log.
 */
#include "console.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "app_can.h"
#include "app_timing.h"
#include "can_guard.h"
#include "can_port.h"
#include "can_trace.h"
#include "cli_parser.h"
#include "console_format.h"
#include "uart_port.h"

#define LOG_PERIOD_MS     (1000U)
#define EVENT_PERIOD_MS   (10U)
/* Start the timers off the 20/50 ms grid, so logging and sending rarely meet. */
#define LOG_OFFSET_MS     (10U)
#define EVENT_OFFSET_MS   (5U)
#define MAX_BYTES_PER_RUN (32U)
#define TYPING_HOLD_MS    (10000U) /* Log pause after the last key of an open line. */
#define ECHO_MAX_PER_BYTE (3U)     /* Backspace echoes as "\b \b". */

/* Bits of pending_log, sent lowest bit first. */
#define LOG_RX   (1U << 0U)
#define LOG_TX   (1U << 1U)
#define LOG_ACK  (1U << 2U)
#define LOG_STAT (1U << 3U)
#define LOG_ALL  (LOG_RX | LOG_TX | LOG_ACK | LOG_STAT)

/* Bits of pending_events, sent lowest bit first. */
#define EVENT_COUNTER (1U << 0U)
#define EVENT_ACK     (1U << 1U)
#define EVENT_TIMEOUT (1U << 2U)
#define EVENT_BUS1    (1U << 3U)
#define EVENT_BUS2    (1U << 4U)
#define EVENT_GUARD1  (1U << 5U)
#define EVENT_GUARD2  (1U << 6U)
#define EVENT_ARB     (1U << 7U)

typedef enum { JOB_NONE = 0, JOB_BOOT, JOB_HELP, JOB_STATUS } job_t;

/* What the last reported events looked like. */
typedef struct {
    uint32_t counter_anomalies;
    bool app_ok;
    bool request_timeout;
    bool response_timeout;
    console_node_state_t node[CAN_PORT_NODE_COUNT];
    can_guard_status_t guard[CAN_PORT_NODE_COUNT];
    uint32_t arbitration_runs;
} snapshot_t;

typedef struct {
    periodic_t log_timer;
    periodic_t event_timer;
    cli_line_t line;
    uint32_t last_input_ms;
    job_t job; /* Multi-line reply in progress. */
    uint32_t job_line;
    char reply[CONSOLE_LINE_SIZE]; /* Single-line reply waiting to be sent. */
    size_t reply_length;
    uint32_t pending_events;
    uint32_t pending_log;
    snapshot_t seen;
} console_t;

static console_t s_console;

static const char *const s_help[] = {
    "[HELP] SET <v0> <v1>    values sent in 0x0A2, 0..255 or 0x00..0xFF\r\n",
    "[HELP] STATUS           counters, errors and jitter\r\n",
    "[HELP] TRACE ON|OFF     print every received frame with its time\r\n",
    "[HELP] RECOVER          retry bus-off recovery after it gave up\r\n",
    "[HELP] TEST CRC ON|OFF  send a wrong CRC in 0x012\r\n",
    "[HELP] TEST CTR REPEAT  send one 0x0A2 counter twice\r\n",
    "[HELP] TEST CTR SKIP n  jump the 0x0A2 counter ahead, n=1..15\r\n",
    "[HELP] TEST CTR LOSE n  do not send n 0x0A2 frames, n=1..50\r\n",
    "[HELP] TEST ARB         let 0x012 and 0x0A2 compete for the bus\r\n",
    "[HELP] TEST HOLD        pause CAN1 reception to force an overrun\r\n",
    "[HELP] HELP             this text\r\n",
};

#define HELP_LINES (sizeof(s_help) / sizeof(s_help[0]))

static bool collect(console_data_t *data, uint32_t now_ms)
{
    data->now_ms = now_ms;
    data->trace_on = can_trace_is_enabled();
    data->trace_dropped = can_trace_dropped();
    return (app_can_get_status(&data->app) == APP_OK) &&
           (can_port_get_stats(CAN_PORT_NODE1, &data->node[CAN_PORT_NODE1]) == APP_OK) &&
           (can_port_get_stats(CAN_PORT_NODE2, &data->node[CAN_PORT_NODE2]) == APP_OK) &&
           (can_guard_get_status(CAN_PORT_NODE1, &data->guard[CAN_PORT_NODE1]) == APP_OK) &&
           (can_guard_get_status(CAN_PORT_NODE2, &data->guard[CAN_PORT_NODE2]) == APP_OK) &&
           (uart_port_get_stats(&data->uart) == APP_OK);
}

static size_t copy_line(char *buffer, size_t size, const char *text)
{
    const size_t length = strlen(text);

    if (length >= size) {
        return 0U;
    }
    (void)memcpy(buffer, text, length + 1U);
    return length;
}

static void set_reply(const char *text)
{
    s_console.reply_length = copy_line(s_console.reply, sizeof(s_console.reply), text);
}

static void start_job(job_t job)
{
    s_console.job = job;
    s_console.job_line = 0U;
}

static snapshot_t take_snapshot(const console_data_t *data)
{
    snapshot_t now = {
        .counter_anomalies = data->app.counter_gaps + data->app.counter_repeats,
        .app_ok = data->app.check.app_ok && !data->app.response_timeout,
        .request_timeout = data->app.request_timeout,
        .response_timeout = data->app.response_timeout,
        .arbitration_runs = data->app.arbitration.runs,
    };

    now.guard[CAN_PORT_NODE1] = data->guard[CAN_PORT_NODE1];
    now.guard[CAN_PORT_NODE2] = data->guard[CAN_PORT_NODE2];
    now.node[CAN_PORT_NODE1] = console_format_node_state(&data->node[CAN_PORT_NODE1]);
    now.node[CAN_PORT_NODE2] = console_format_node_state(&data->node[CAN_PORT_NODE2]);
    return now;
}

app_error_t console_init(uint32_t now_ms)
{
    console_data_t data;

    s_console = (console_t){0};
    if ((periodic_init(&s_console.log_timer, LOG_PERIOD_MS,
                       now_ms - (LOG_PERIOD_MS - LOG_OFFSET_MS)) != APP_OK) ||
        (periodic_init(&s_console.event_timer, EVENT_PERIOD_MS,
                       now_ms - (EVENT_PERIOD_MS - EVENT_OFFSET_MS)) != APP_OK) ||
        !collect(&data, now_ms)) {
        return APP_ERR_PARAM;
    }

    s_console.seen = take_snapshot(&data);
    start_job(JOB_BOOT);
    return APP_OK;
}

/* ---------- Commands ---------- */

static void execute_counter_test(app_can_counter_fault_t fault, uint8_t n)
{
    set_reply((app_can_inject_counter(fault, n) == APP_OK)
                  ? "[OK] TEST CTR\r\n"
                  : "[ERR] SKIP needs 1..15, LOSE needs 1..50\r\n");
}

static void execute_trace(bool enable)
{
    can_trace_enable(enable);
    if (enable) {
        set_reply("[OK] TRACE ON\r\n");
        return;
    }
    (void)snprintf(s_console.reply, sizeof(s_console.reply), "[OK] TRACE OFF dropped=%lu\r\n",
                   (unsigned long)can_trace_dropped());
    s_console.reply_length = strlen(s_console.reply);
}

/* Test and trace commands. Returns false for any other command. */
static bool execute_test(const cli_command_t *command)
{
    bool handled = true;

    switch (command->kind) {
    case CLI_TRACE:
        execute_trace(command->enable);
        break;
    case CLI_RECOVER:
        can_guard_restart();
        set_reply("[OK] RECOVER\r\n");
        break;
    case CLI_TEST_CRC:
        app_can_set_crc_fault(command->enable);
        set_reply(command->enable ? "[OK] TEST CRC fault=ON\r\n" : "[OK] TEST CRC fault=OFF\r\n");
        break;
    case CLI_TEST_CTR_REPEAT:
        execute_counter_test(APP_CAN_COUNTER_REPEAT, 0U);
        break;
    case CLI_TEST_CTR_SKIP:
        execute_counter_test(APP_CAN_COUNTER_SKIP, command->value0);
        break;
    case CLI_TEST_CTR_LOSE:
        execute_counter_test(APP_CAN_COUNTER_LOSE, command->value0);
        break;
    case CLI_TEST_ARB:
        app_can_start_arbitration();
        set_reply("[OK] TEST ARB\r\n");
        break;
    case CLI_TEST_HOLD:
        app_can_hold_rx();
        set_reply("[OK] TEST HOLD CAN1 reception paused\r\n");
        break;
    default:
        handled = false;
        break;
    }
    return handled;
}

static void execute(const cli_command_t *command)
{
    if (execute_test(command)) {
        return;
    }

    switch (command->kind) {
    case CLI_HELP:
        start_job(JOB_HELP);
        break;
    case CLI_STATUS:
        start_job(JOB_STATUS);
        break;
    case CLI_SET:
        app_can_set_values(command->value0, command->value1);
        (void)snprintf(s_console.reply, sizeof(s_console.reply),
                       "[OK] SET b0=0x%02X b1=0x%02X\r\n", (unsigned int)command->value0,
                       (unsigned int)command->value1);
        s_console.reply_length = strlen(s_console.reply);
        break;
    case CLI_ERR_UNKNOWN:
        set_reply("[ERR] unknown command, type HELP\r\n");
        break;
    case CLI_ERR_ARGS:
        set_reply("[ERR] wrong arguments, type HELP\r\n");
        break;
    case CLI_ERR_VALUE:
        set_reply("[ERR] value must be 0..255 or 0x00..0xFF\r\n");
        break;
    case CLI_EMPTY:
    default:
        break;
    }
}

static bool reply_in_progress(void)
{
    return (s_console.reply_length > 0U) || (s_console.job != JOB_NONE);
}

/* True while a line is being typed, so the log does not scroll it away. */
static bool typing(uint32_t now_ms)
{
    return (s_console.line.length > 0U) &&
           ((uint32_t)(now_ms - s_console.last_input_ms) < TYPING_HOLD_MS);
}

/* Show what the byte did to the line. Best effort: lost if the buffer is full. */
static void echo(uint8_t byte, uint8_t length_before, cli_line_status_t status)
{
    char text[ECHO_MAX_PER_BYTE] = {(char)byte, '\0', '\0'};
    size_t length = 0U;

    if (status != CLI_LINE_PENDING) {
        if (length_before > 0U) {
            text[0] = '\r';
            text[1] = '\n';
            length = 2U;
        }
    } else if (s_console.line.length > length_before) {
        length = 1U;
    } else if (s_console.line.length < length_before) {
        text[0] = '\b';
        text[1] = ' ';
        text[2] = '\b';
        length = ECHO_MAX_PER_BYTE;
    } else {
        /* Ignored byte. */
    }

    if (length > 0U) {
        (void)uart_port_write(text, length);
    }
}

/* Commands wait in the UART buffer until the previous reply is out. */
static void poll_commands(uint32_t now_ms)
{
    uint8_t byte;
    cli_command_t command;

    for (uint32_t i = 0U; (i < MAX_BYTES_PER_RUN) && !reply_in_progress(); i++) {
        if (uart_port_read(&byte) != APP_OK) {
            return;
        }

        const uint8_t length_before = s_console.line.length;
        const cli_line_status_t status = cli_line_feed(&s_console.line, byte);

        s_console.last_input_ms = now_ms;
        echo(byte, length_before, status);

        if (status == CLI_LINE_TOO_LONG) {
            set_reply("[ERR] line too long\r\n");
        } else if ((status == CLI_LINE_READY) &&
                   (cli_parse(s_console.line.text, &command) == APP_OK)) {
            execute(&command);
        } else {
            /* Line not finished yet. */
        }
    }
}

/* ---------- Events ---------- */

static bool guard_changed(const snapshot_t *now, can_port_node_t node)
{
    const can_guard_status_t *a = &now->guard[node];
    const can_guard_status_t *b = &s_console.seen.guard[node];

    /* attempts returning to zero after a stable time is not worth a line. */
    return (a->state != b->state) || (a->attempts > b->attempts) ||
           (a->recoveries != b->recoveries);
}

static void detect_events(uint32_t now_ms)
{
    console_data_t data;
    snapshot_t now;

    if (!collect(&data, now_ms)) {
        return;
    }

    now = take_snapshot(&data);
    if (now.counter_anomalies != s_console.seen.counter_anomalies) {
        s_console.pending_events |= EVENT_COUNTER;
    }
    if (now.app_ok != s_console.seen.app_ok) {
        s_console.pending_events |= EVENT_ACK;
    }
    if ((now.request_timeout != s_console.seen.request_timeout) ||
        (now.response_timeout != s_console.seen.response_timeout)) {
        s_console.pending_events |= EVENT_TIMEOUT;
    }
    if (now.node[CAN_PORT_NODE1] != s_console.seen.node[CAN_PORT_NODE1]) {
        s_console.pending_events |= EVENT_BUS1;
    }
    if (now.node[CAN_PORT_NODE2] != s_console.seen.node[CAN_PORT_NODE2]) {
        s_console.pending_events |= EVENT_BUS2;
    }
    if (guard_changed(&now, CAN_PORT_NODE1)) {
        s_console.pending_events |= EVENT_GUARD1;
    }
    if (guard_changed(&now, CAN_PORT_NODE2)) {
        s_console.pending_events |= EVENT_GUARD2;
    }
    if (now.arbitration_runs != s_console.seen.arbitration_runs) {
        s_console.pending_events |= EVENT_ARB;
    }
    s_console.seen = now;
}

/* ---------- Output: at most one line per call ---------- */

/* Length 0 means "nothing to send", which counts as done. */
static bool send_line(const char *line, size_t length)
{
    return (length == 0U) || (uart_port_write(line, length) == APP_OK);
}

static uint32_t lowest_bit(uint32_t mask)
{
    return mask & (~mask + 1U);
}

static size_t build_boot_line(char *line, size_t size, const console_data_t *data)
{
    size_t length = 0U;

    if (s_console.job_line == 0U) {
        length = copy_line(line, size,
                           "[BOOT] CAN1 practice / CAN2 verify | UART 115200-8-N-1\r\n");
    } else if (s_console.job_line == 1U) {
        length = console_format_can(line, size, data);
    } else if (s_console.job_line == 2U) {
        length = copy_line(line, size, "[INFO] type HELP for commands\r\n");
    } else {
        /* No more lines. */
    }
    return length;
}

static size_t build_job_line(char *line, size_t size, const console_data_t *data)
{
    size_t length = 0U;

    switch (s_console.job) {
    case JOB_BOOT:
        length = build_boot_line(line, size, data);
        break;
    case JOB_HELP:
        if (s_console.job_line < HELP_LINES) {
            length = copy_line(line, size, s_help[s_console.job_line]);
        }
        break;
    case JOB_STATUS:
        length = console_format_status(line, size, data, s_console.job_line);
        break;
    case JOB_NONE:
    default:
        break;
    }
    return length;
}

static size_t build_event_line(char *line, size_t size, const console_data_t *data, uint32_t event)
{
    size_t length = 0U;

    switch (event) {
    case EVENT_COUNTER:
        length = console_format_counter(line, size, data);
        break;
    case EVENT_ACK:
        length = console_format_ack(line, size, data);
        break;
    case EVENT_TIMEOUT:
        length = console_format_timeout(line, size, data);
        break;
    case EVENT_BUS1:
        length = console_format_bus(line, size, data, CAN_PORT_NODE1);
        break;
    case EVENT_BUS2:
        length = console_format_bus(line, size, data, CAN_PORT_NODE2);
        break;
    case EVENT_GUARD1:
        length = console_format_guard(line, size, data, CAN_PORT_NODE1);
        break;
    case EVENT_GUARD2:
        length = console_format_guard(line, size, data, CAN_PORT_NODE2);
        break;
    case EVENT_ARB:
        length = console_format_arbitration(line, size, data);
        break;
    default:
        break;
    }
    return length;
}

static size_t build_log_line(char *line, size_t size, const console_data_t *data, uint32_t entry)
{
    size_t length = 0U;

    switch (entry) {
    case LOG_RX:
        length = console_format_rx(line, size, data);
        break;
    case LOG_TX:
        length = console_format_tx(line, size, data);
        break;
    case LOG_ACK:
        length = console_format_ack(line, size, data);
        break;
    case LOG_STAT:
        length = console_format_stat(line, size, data);
        break;
    default:
        break;
    }
    return length;
}

static void emit_job_line(const console_data_t *data)
{
    char line[CONSOLE_LINE_SIZE];
    const size_t length = build_job_line(line, sizeof(line), data);

    if (length == 0U) {
        s_console.job = JOB_NONE; /* Past the last line. */
    } else if (send_line(line, length)) {
        s_console.job_line++;
    } else {
        /* Buffer full: the same line is retried. */
    }
}

/* Returns false when there is no traced frame to print. */
static bool emit_trace_line(void)
{
    can_trace_entry_t entry;
    char line[CONSOLE_LINE_SIZE];

    if (can_trace_peek(&entry) != APP_OK) {
        return false;
    }
    if (send_line(line, console_format_trace(line, sizeof(line), &entry))) {
        can_trace_discard();
    }
    return true;
}

static void emit_one_line(uint32_t now_ms)
{
    console_data_t data;
    char line[CONSOLE_LINE_SIZE];

    if (s_console.reply_length > 0U) {
        if (send_line(s_console.reply, s_console.reply_length)) {
            s_console.reply_length = 0U;
        }
        return;
    }
    if ((s_console.job == JOB_NONE) && typing(now_ms)) {
        return; /* Events and log lines stay pending while a line is typed. */
    }
    if ((s_console.job == JOB_NONE) && (s_console.pending_events == 0U) &&
        (emit_trace_line() || (s_console.pending_log == 0U))) {
        return;
    }
    if (!collect(&data, now_ms)) {
        return;
    }

    if (s_console.job != JOB_NONE) {
        emit_job_line(&data);
    } else if (s_console.pending_events != 0U) {
        const uint32_t event = lowest_bit(s_console.pending_events);

        if (send_line(line, build_event_line(line, sizeof(line), &data, event))) {
            s_console.pending_events &= ~event;
        }
    } else {
        const uint32_t entry = lowest_bit(s_console.pending_log);

        if (send_line(line, build_log_line(line, sizeof(line), &data, entry))) {
            s_console.pending_log &= ~entry;
        }
    }
}

void console_process(uint32_t now_ms)
{
    uart_port_poll();

    if (periodic_is_due(&s_console.log_timer, now_ms)) {
        s_console.pending_log = LOG_ALL;
    }
    if (periodic_is_due(&s_console.event_timer, now_ms)) {
        detect_events(now_ms);
    }

    poll_commands(now_ms);
    emit_one_line(now_ms);
}
