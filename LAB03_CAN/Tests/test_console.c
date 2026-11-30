/**
 * @file  test_console.c
 * @brief Host (PC) tests for cli_parser, console_format and console.
 *
 * Uses the real app_can with a fake can_port and a fake uart_port.
 * This file is NOT part of the firmware build. Run from the project root:
 *
 *   gcc -std=c11 -Wall -Wextra -Werror -ICore/Inc Tests/test_console.c Core/Src/console.c Core/Src/console_format.c Core/Src/cli_parser.c Core/Src/app_can.c Core/Src/app_timing.c Core/Src/can_guard.c Core/Src/can_trace.c Core/Src/can_frames.c Core/Src/crc8_j1850.c -o Tests/test_console.exe
 *   Tests/test_console.exe
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app_can.h"
#include "can_frames.h"
#include "can_port.h"
#include "cli_parser.h"
#include "can_guard.h"
#include "can_trace.h"
#include "console.h"
#include "console_format.h"
#include "dwt_clock.h"
#include "uart_port.h"

static uint32_t s_checks;
static uint32_t s_failures;

#define CHECK(cond)                                                     \
    do {                                                                \
        s_checks++;                                                     \
        if (!(cond)) {                                                  \
            s_failures++;                                               \
            printf("  FAIL %s:%d  %s\n", __func__, __LINE__, #cond);    \
        }                                                               \
    } while (0)

/* ---------- Fakes ---------- */

#define OUT_SIZE (32768U)

static struct {
    can_frame_t rx[CAN_PORT_NODE_COUNT][16];
    uint32_t head[CAN_PORT_NODE_COUNT];
    uint32_t tail[CAN_PORT_NODE_COUNT];
    can_port_stats_t stats[CAN_PORT_NODE_COUNT];
    bool bus_connected;
    bool drop_next_request;
    char out[OUT_SIZE];
    uint32_t out_len;
    uint32_t writes_this_step;
    uint32_t max_writes_per_step;
    bool uart_full;
    const char *input;
    uint32_t recover_calls;
    bool rx_held;
} fake;

static uint32_t s_now;

/* Frames are stamped with the simulated time. */
uint32_t dwt_clock_cycles(void)
{
    return s_now * 168000U;
}

static void deliver(can_port_node_t node, const can_frame_t *frame, uint32_t delay_us)
{
    can_frame_t copy = *frame;

    copy.timestamp = dwt_clock_cycles() + (delay_us * 168U);
    fake.rx[node][fake.head[node] % 16U] = copy;
    fake.head[node]++;
    fake.stats[node].rx_frames++;
}

/* Two competing frames: 0x012 arrives 480 us and 0x0A2 720 us after the start. */
app_error_t can_port_send_extra(can_port_node_t node, const can_frame_t *frame)
{
    fake.stats[node].tx_frames++;
    if (frame->id == 0x012U) {
        deliver(CAN_PORT_NODE2, frame, 480U);
    } else if (frame->id == 0x0A2U) {
        deliver(CAN_PORT_NODE1, frame, 720U);
    } else {
        /* The filler passes no filter. */
    }
    return APP_OK;
}

app_error_t can_port_recover(can_port_node_t node)
{
    (void)node;
    fake.recover_calls++;
    return APP_OK;
}

app_error_t can_port_hold_rx(can_port_node_t node, bool hold)
{
    CHECK(node == CAN_PORT_NODE1);
    fake.rx_held = hold;
    return APP_OK;
}

app_error_t can_port_send(can_port_node_t node, const can_frame_t *frame)
{
    const can_port_node_t peer =
        (node == CAN_PORT_NODE1) ? CAN_PORT_NODE2 : CAN_PORT_NODE1;

    if (!fake.bus_connected) {
        return APP_ERR_BUSY;
    }
    fake.stats[node].tx_frames++;
    if ((node == CAN_PORT_NODE2) && fake.drop_next_request) {
        fake.drop_next_request = false;
        return APP_OK;
    }
    deliver(peer, frame, 0U);
    return APP_OK;
}

app_error_t can_port_receive(can_port_node_t node, can_frame_t *frame)
{
    if (fake.head[node] == fake.tail[node]) {
        return APP_ERR_EMPTY;
    }
    *frame = fake.rx[node][fake.tail[node] % 16U];
    fake.tail[node]++;
    return APP_OK;
}

app_error_t can_port_get_stats(can_port_node_t node, can_port_stats_t *stats)
{
    *stats = fake.stats[node];
    return APP_OK;
}

app_error_t uart_port_write(const char *text, size_t length)
{
    const bool is_line = (text[0] == '['); /* Anything else is echoed input. */

    if (is_line) {
        CHECK((length >= 2U) && (text[length - 1U] == '\n') && (text[length - 2U] == '\r'));
        CHECK(strlen(text) == length);
    }
    if (fake.uart_full) {
        return APP_ERR_FULL;
    }
    fake.writes_this_step += is_line ? 1U : 0U;
    if ((fake.out_len + length) < OUT_SIZE) {
        memcpy(&fake.out[fake.out_len], text, length);
        fake.out_len += (uint32_t)length;
        fake.out[fake.out_len] = '\0';
    }
    return APP_OK;
}

app_error_t uart_port_read(uint8_t *byte)
{
    if ((fake.input == NULL) || (*fake.input == '\0')) {
        return APP_ERR_EMPTY;
    }
    *byte = (uint8_t)*fake.input;
    fake.input++;
    return APP_OK;
}

void uart_port_poll(void) {}

app_error_t uart_port_get_stats(uart_port_stats_t *stats)
{
    memset(stats, 0, sizeof(*stats));
    return APP_OK;
}

/* ---------- Helpers ---------- */

static void setup(void)
{
    memset(&fake, 0, sizeof(fake));
    fake.bus_connected = true;
    fake.stats[0].started = true;
    fake.stats[1].started = true;
    s_now = 5000U;
    CHECK(app_can_init(s_now, 168U) == APP_OK);
    CHECK(can_trace_init(168U) == APP_OK);
    can_guard_init(s_now);
    CHECK(console_init(s_now) == APP_OK);
}

static void run(uint32_t ms)
{
    for (uint32_t i = 0U; i < (ms * 5U); i++) { /* Five loop passes per ms. */
        if ((i % 5U) == 0U) {
            s_now++;
        }
        app_can_process(s_now);
        can_guard_process(s_now);
        fake.writes_this_step = 0U;
        console_process(s_now);
        if (fake.writes_this_step > fake.max_writes_per_step) {
            fake.max_writes_per_step = fake.writes_this_step;
        }
    }
}

static void clear_output(void)
{
    fake.out_len = 0U;
    fake.out[0] = '\0';
}

static bool has(const char *text)
{
    return strstr(fake.out, text) != NULL;
}

static uint32_t count(const char *text)
{
    uint32_t n = 0U;

    for (const char *p = strstr(fake.out, text); p != NULL; p = strstr(p + 1, text)) {
        n++;
    }
    return n;
}

static void command(const char *text)
{
    clear_output();
    fake.input = text;
    run(20U);
}

static cli_command_t parse(const char *text)
{
    cli_command_t result;

    memset(&result, 0xFF, sizeof(result));
    CHECK(cli_parse(text, &result) == APP_OK);
    return result;
}

/* ---------- cli_parser ---------- */

static void test_parse_set(void)
{
    const cli_command_t hex = parse("SET 0x12 0x34");
    const cli_command_t dec = parse("  set   255\t0  ");
    const cli_command_t mix = parse("Set 0XfF 09");

    CHECK((hex.kind == CLI_SET) && (hex.value0 == 0x12U) && (hex.value1 == 0x34U));
    CHECK((dec.kind == CLI_SET) && (dec.value0 == 255U) && (dec.value1 == 0U));
    CHECK((mix.kind == CLI_SET) && (mix.value0 == 0xFFU) && (mix.value1 == 9U));
}

static void test_parse_set_rejects_bad_values(void)
{
    static const char *const bad_value[] = {
        "SET 256 0", "SET 0 256", "SET 0x100 1", "SET -1 2", "SET 1 +2", "SET 12ab 1",
        "SET 0x 1", "SET x12 1", "SET 1.5 2", "SET 99999999999 1", "SET 0x1G 1",
        "SET 4294967296 1", "SET 4294967297 1"};
    static const char *const bad_args[] = {"SET", "SET 1", "SET 1 2 3"};

    for (size_t i = 0U; i < (sizeof(bad_value) / sizeof(bad_value[0])); i++) {
        CHECK(parse(bad_value[i]).kind == CLI_ERR_VALUE);
    }
    for (size_t i = 0U; i < (sizeof(bad_args) / sizeof(bad_args[0])); i++) {
        CHECK(parse(bad_args[i]).kind == CLI_ERR_ARGS);
    }
}

static void test_parse_other_commands(void)
{
    CHECK(parse("STATUS").kind == CLI_STATUS);
    CHECK(parse("help").kind == CLI_HELP);
    CHECK(parse("").kind == CLI_EMPTY);
    CHECK(parse("   ").kind == CLI_EMPTY);
    CHECK((parse("TEST CRC ON").kind == CLI_TEST_CRC) && parse("test crc on").enable);
    CHECK((parse("TEST CRC OFF").kind == CLI_TEST_CRC) && !parse("TEST CRC OFF").enable);
    CHECK(parse("TEST CRC").kind == CLI_ERR_ARGS);
    CHECK(parse("TEST CRC MAYBE").kind == CLI_ERR_ARGS);
    CHECK(parse("TEST SUM ON").kind == CLI_ERR_ARGS);
    CHECK(parse("TEST CRC ON NOW").kind == CLI_ERR_ARGS);
    CHECK(parse("STATUS NOW").kind == CLI_ERR_ARGS);
    CHECK(parse("HELP ME").kind == CLI_ERR_ARGS);
    CHECK(parse("SETX 1 2").kind == CLI_ERR_UNKNOWN);
    CHECK(parse("SE 1 2").kind == CLI_ERR_UNKNOWN);
    CHECK(parse("0x12").kind == CLI_ERR_UNKNOWN);
    CHECK(parse("SET 1 2 3 4 5 6 7 8").kind == CLI_ERR_ARGS);
    CHECK(cli_parse(NULL, &(cli_command_t){0}) == APP_ERR_PARAM);
    CHECK(cli_parse("SET", NULL) == APP_ERR_PARAM);
}

static cli_line_status_t feed(cli_line_t *line, const char *text)
{
    cli_line_status_t status = CLI_LINE_PENDING;

    for (const char *p = text; *p != '\0'; p++) {
        status = cli_line_feed(line, (uint8_t)*p);
    }
    return status;
}

static void test_line_endings_and_editing(void)
{
    cli_line_t line = {0};

    CHECK(feed(&line, "SET 1 2") == CLI_LINE_PENDING);
    CHECK(feed(&line, "\r") == CLI_LINE_READY);
    CHECK(strcmp(line.text, "SET 1 2") == 0);
    CHECK(feed(&line, "\n") == CLI_LINE_READY); /* CR LF gives an empty line. */
    CHECK(strcmp(line.text, "") == 0);
    CHECK(feed(&line, "HELPX\b\r") == CLI_LINE_READY);
    CHECK(strcmp(line.text, "HELP") == 0);
    CHECK(feed(&line, "\b\b\x7F" "A\x01\x1B" "B\n") == CLI_LINE_READY);
    CHECK(strcmp(line.text, "AB") == 0);
    CHECK(cli_line_feed(NULL, 'a') == CLI_LINE_PENDING);
}

static void test_long_line_is_rejected_then_recovers(void)
{
    cli_line_t line = {0};

    for (uint32_t i = 0U; i < (CLI_LINE_SIZE - 1U); i++) {
        CHECK(cli_line_feed(&line, 'x') == CLI_LINE_PENDING);
    }
    CHECK(feed(&line, "\r") == CLI_LINE_READY); /* Exactly full still works. */
    CHECK(strlen(line.text) == (CLI_LINE_SIZE - 1U));
    for (uint32_t i = 0U; i < 500U; i++) {
        CHECK(cli_line_feed(&line, 'y') == CLI_LINE_PENDING);
    }
    CHECK(feed(&line, "\r") == CLI_LINE_TOO_LONG);
    CHECK(feed(&line, "HELP\r") == CLI_LINE_READY);
    CHECK(strcmp(line.text, "HELP") == 0);
}

/* ---------- console: start-up and periodic log ---------- */

static void test_boot_lines(void)
{
    setup();
    run(5U);
    CHECK(has("[BOOT] CAN1 practice / CAN2 verify | UART 115200-8-N-1\r\n"));
    CHECK(has("[CAN] bitrate=500k standard=11bit mode=normal CAN1=OK CAN2=OK\r\n"));
    setup();
    fake.stats[1].started = false;
    run(5U);
    CHECK(has("CAN1=OK CAN2=ERR\r\n"));
}

static void test_waiting_lines_without_traffic(void)
{
    setup();
    fake.bus_connected = false;
    run(1200U);
    CHECK(has("[RX] CAN1 id=0x0A2 waiting\r\n"));
    CHECK(has("[TX] CAN1 id=0x012 waiting\r\n"));
    CHECK(has("[ACK] CAN2 id=0x012 waiting\r\n"));
    CHECK(has("[STAT] rx_err=0 tx_err=0 overrun=0 bus_off=0\r\n"));
}

static void test_periodic_group_matches_lab_format(void)
{
    setup();
    run(2000U);
    clear_output();
    run(1000U);
    CHECK(count("[RX] CAN1 id=0x0A2 dlc=8 b0=0x12 b1=0x34 ctr=0x") == 1U);
    CHECK(has(" gap=OK\r\n"));
    CHECK(count("[TX] CAN1 id=0x012 cycle=50ms b2=0x46 crc=0xCE jitter=") == 1U);
    CHECK(count("[ACK] CAN2 id=0x012 sum=OK crc=OK app=OK\r\n") == 1U);
    CHECK(count("[STAT] ") == 1U);
    CHECK(count("\r\n") == 4U); /* Nothing else while nothing changes. */
}

static void test_one_line_per_call(void)
{
    setup();
    fake.input = "STATUS\rHELP\rSET 1 2\r";
    run(3000U);
    CHECK(fake.max_writes_per_step == 1U);
}

/* ---------- console: commands ---------- */

static void test_set_command_reaches_the_bus(void)
{
    setup();
    run(200U);
    command("SET 0xFF 0x02\r\n");
    CHECK(count("[OK] SET b0=0xFF b1=0x02\r\n") == 1U);
    run(1500U);
    CHECK(has("b0=0xFF b1=0x02"));
    CHECK(has("b2=0x01 crc=0x19")); /* T3: the sum wraps past 0xFF. */
    CHECK(has("sum=OK crc=OK app=OK"));
}

static void test_invalid_commands_change_nothing(void)
{
    setup();
    run(200U);
    command("SET 256 1\r");
    CHECK(has("[ERR] value must be 0..255 or 0x00..0xFF\r\n"));
    command("SET 1\r");
    CHECK(has("[ERR] wrong arguments, type HELP\r\n"));
    command("FOO\r");
    CHECK(has("[ERR] unknown command, type HELP\r\n"));
    command("\r\n\r\n");
    CHECK(!has("[ERR]") && !has("[OK]"));
    command("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r");
    CHECK(has("[ERR] line too long\r\n"));
    clear_output();
    run(1100U);
    CHECK(has("b0=0x12 b1=0x34"));
}

static void test_help_lists_every_command(void)
{
    setup();
    run(50U);
    command("HELP\r");
    CHECK(has("SET <v0> <v1>") && has("STATUS") && has("TEST CRC ON|OFF"));
}

static void test_status_reports_both_nodes(void)
{
    setup();
    fake.stats[0].bus_errors = 11U;
    fake.stats[1].bus_off_count = 3U;
    fake.stats[1].tec = 248U;
    run(200U);
    command("STATUS\r");
    CHECK(has("[STATUS] uptime="));
    CHECK(has("[STATUS] CAN1 ") && has("bus_err=11"));
    CHECK(has("[STATUS] CAN2 ") && has("bus_off=3") && has("tec=248"));
    CHECK(has("[STATUS] jitter "));
    CHECK(has("crc_fault=OFF"));
    CHECK(has("0x0A2=") && has("0x012="));
}

static void test_commands_are_queued_behind_long_replies(void)
{
    setup();
    run(50U);
    command("STATUS\rSET 9 8\r");
    CHECK(has("[STATUS] uptime=") && has("[OK] SET b0=0x09 b1=0x08"));
    command("SET 1 2\rSET 3 4\rBAD\rSET 5 6\r"); /* Every command gets its answer. */
    CHECK(has("b0=0x01 b1=0x02") && has("b0=0x03 b1=0x04") && has("b0=0x05 b1=0x06"));
    CHECK(count("[OK] SET") == 3U);
    CHECK(count("[ERR] unknown") == 1U);
}

static void test_crc_fault_mode(void)
{
    setup();
    run(200U);
    command("TEST CRC ON\r");
    CHECK(has("[OK] TEST CRC fault=ON\r\n"));
    run(100U);
    CHECK(has("[ACK] CAN2 id=0x012 sum=OK crc=ERR app=ERR\r\n")); /* Reported at once. */
    clear_output();
    run(1000U);
    CHECK(has("crc=0x31")); /* 0xCE inverted. */
    command("TEST CRC OFF\r");
    CHECK(has("[OK] TEST CRC fault=OFF\r\n"));
    run(100U);
    CHECK(has("[ACK] CAN2 id=0x012 sum=OK crc=OK app=OK\r\n"));
}

/* ---------- test modes, trace and recovery ---------- */

static void test_parse_test_modes(void)
{
    CHECK((parse("TRACE ON").kind == CLI_TRACE) && parse("trace on").enable);
    CHECK((parse("TRACE OFF").kind == CLI_TRACE) && !parse("TRACE OFF").enable);
    CHECK(parse("TRACE").kind == CLI_ERR_ARGS);
    CHECK(parse("TRACE MAYBE").kind == CLI_ERR_ARGS);
    CHECK(parse("TRACE ON NOW").kind == CLI_ERR_ARGS);
    CHECK(parse("RECOVER").kind == CLI_RECOVER);
    CHECK(parse("RECOVER 1").kind == CLI_ERR_ARGS);
    CHECK(parse("TEST CTR REPEAT").kind == CLI_TEST_CTR_REPEAT);
    CHECK((parse("TEST CTR SKIP 3").kind == CLI_TEST_CTR_SKIP) &&
          (parse("TEST CTR SKIP 3").value0 == 3U));
    CHECK((parse("test ctr lose 0x10").kind == CLI_TEST_CTR_LOSE) &&
          (parse("test ctr lose 0x10").value0 == 16U));
    CHECK(parse("TEST CTR SKIP").kind == CLI_ERR_ARGS);
    CHECK(parse("TEST CTR SKIP x").kind == CLI_ERR_VALUE);
    CHECK(parse("TEST CTR REPEAT 1").kind == CLI_ERR_ARGS);
    CHECK(parse("TEST CTR JUMP 1").kind == CLI_ERR_ARGS);
    CHECK(parse("TEST CTR LOSE 1 2").kind == CLI_ERR_ARGS);
    CHECK(parse("TEST ARB").kind == CLI_TEST_ARB);
    CHECK(parse("TEST HOLD").kind == CLI_TEST_HOLD);
    CHECK(parse("TEST ARB 1").kind == CLI_ERR_ARGS);
    CHECK(parse("TEST").kind == CLI_ERR_ARGS);
}

static void test_trace_prints_every_frame(void)
{
    setup();
    run(500U);
    command("TRACE ON\r");
    CHECK(has("[OK] TRACE ON\r\n"));
    run(980U); /* One second in total. */
    CHECK((count("CAN1<- 0x0A2 8 12 34 00 00 00 00 0") >= 48U));
    CHECK((count("CAN2<- 0x012 8 12 34 46 00 00 00 00 CE") >= 19U));
    CHECK(has("dt=20000us") && has("dt=50000us"));
    CHECK(has("[STAT] ")); /* The normal log goes on. */
    command("TRACE OFF\r");
    CHECK(has("[OK] TRACE OFF dropped=0\r\n"));
    run(100U);
    clear_output();
    run(500U);
    CHECK(!has("[TRACE]"));
}

static void test_trace_backlog_is_printed_after_uart_pressure(void)
{
    setup();
    run(500U);
    command("TRACE ON\r");
    clear_output();
    fake.uart_full = true;
    run(500U);
    fake.uart_full = false;
    run(100U);
    CHECK(count("[TRACE]") >= 30U);
    CHECK(can_trace_dropped() == 0U);
}

static void test_counter_fault_commands(void)
{
    setup();
    run(300U);
    command("TEST CTR SKIP 3\r");
    CHECK(has("[OK] TEST CTR\r\n"));
    run(100U);
    CHECK(has("[EVT] CAN1 counter gaps=1 repeats=0 missed=3\r\n"));
    command("TEST CTR REPEAT\r");
    run(100U);
    CHECK(has("[EVT] CAN1 counter gaps=1 repeats=1 missed=3\r\n"));
    command("TEST CTR LOSE 2\r");
    run(200U);
    CHECK(has("[EVT] CAN1 counter gaps=2 repeats=1 missed=5\r\n"));
    command("TEST CTR SKIP 16\r");
    CHECK(has("[ERR] SKIP needs 1..15, LOSE needs 1..50\r\n"));
}

static void test_arbitration_command(void)
{
    setup();
    run(300U);
    command("TEST ARB\r");
    CHECK(has("[OK] TEST ARB\r\n"));
    run(200U);
    CHECK(count("[ARB] run=1 0x012 at +480us, 0x0A2 at +720us: PASS 0x012 won\r\n") == 1U);
    CHECK(!has("[EVT]")); /* The extra frames disturb nothing. */
    command("TEST ARB\r");
    run(200U);
    CHECK(has("[ARB] run=2 "));
}

static void test_hold_command(void)
{
    setup();
    run(300U);
    command("TEST HOLD\r");
    CHECK(has("[OK] TEST HOLD"));
    CHECK(fake.rx_held);
    run(200U);
    CHECK(!fake.rx_held);
}

static void test_recovery_events_and_command(void)
{
    setup();
    run(300U);
    clear_output();
    fake.stats[1].bus_off = true;
    run(8000U);
    CHECK(has("[BUS] CAN2 state=BUS-OFF"));
    CHECK(has("[REC] CAN2 recovery=WAITING attempts=1/5 recovered=0\r\n"));
    CHECK(has("[REC] CAN2 recovery=WAITING attempts=5/5 recovered=0\r\n"));
    CHECK(count("[REC] CAN2 recovery=GAVE-UP attempts=5/5") == 1U);
    CHECK(fake.recover_calls == 5U);
    command("RECOVER\r");
    CHECK(has("[OK] RECOVER\r\n"));
    run(150U); /* First attempt after 100 ms, the second 200 ms later. */
    CHECK(fake.recover_calls == 6U);
    fake.stats[1].bus_off = false;
    run(100U);
    CHECK(has("[REC] CAN2 recovery=OK attempts=1/5 recovered=1\r\n"));
    CHECK(!has("[REC] CAN1"));
}

static void test_stale_values_are_not_shown_as_current(void)
{
    setup();
    run(1500U);
    fake.bus_connected = false;
    run(400U);
    clear_output();
    run(1000U);
    CHECK(has("[ACK] CAN2 id=0x012 sum=- crc=- app=STALE\r\n"));
    CHECK(has("[TX] CAN1 id=0x012 STOPPED\r\n"));
    CHECK(has("gap=OK TIMEOUT\r\n"));
    CHECK(!has("app=OK") && !has("jitter="));
    fake.bus_connected = true;
    run(200U);
    CHECK(has("app=OK"));
}

/* ---------- console: typing ---------- */

static void test_typed_text_is_echoed(void)
{
    setup();
    run(200U);
    command("SEX\bT 1 2\r\n");
    CHECK(has("SEX\b \bT 1 2\r\n[OK] SET b0=0x01 b1=0x02\r\n"));
    command("\b\b\r\n\r\n"); /* Nothing to delete, empty lines: no echo. */
    CHECK(fake.out_len == 0U);
}

static void test_log_pauses_while_typing(void)
{
    setup();
    run(2000U);
    clear_output();
    fake.input = "SET 7";
    run(100U);
    fake.drop_next_request = true; /* Events wait too, but are not lost. */
    run(3000U);
    CHECK(strcmp(fake.out, "SET 7") == 0);
    fake.input = " 8\r";
    run(50U);
    CHECK(has("SET 7 8\r\n[OK] SET b0=0x07 b1=0x08\r\n"));
    CHECK(has("[EVT] CAN1 counter gaps=1"));
    run(1500U);
    CHECK(has("[STAT] "));
}

static void test_log_resumes_when_typing_is_abandoned(void)
{
    setup();
    run(2000U);
    clear_output();
    fake.input = "SE";
    run(9000U);
    CHECK(!has("[STAT]"));
    run(3000U);
    CHECK(has("[STAT]")); /* 10 s without a key. */
    fake.input = "T 3 4\r"; /* The half-typed line is still there. */
    run(100U);
    CHECK(has("[OK] SET b0=0x03 b1=0x04"));
}

static void test_log_resumes_when_line_is_deleted(void)
{
    setup();
    run(2000U);
    clear_output();
    fake.input = "AB\b\b";
    run(1500U);
    CHECK(has("[STAT]"));
}

/* ---------- console: events ---------- */

static void test_counter_gap_event(void)
{
    setup();
    run(300U);
    clear_output();
    fake.drop_next_request = true;
    run(100U);
    CHECK(count("[EVT] CAN1 counter gaps=1 repeats=0 missed=1\r\n") == 1U);
}

static void test_timeout_event(void)
{
    setup();
    run(300U);
    clear_output();
    fake.bus_connected = false;
    run(400U);
    CHECK(has("[EVT] timeout 0x0A2=YES 0x012=NO\r\n"));
    CHECK(has("[EVT] timeout 0x0A2=YES 0x012=YES\r\n"));
    fake.bus_connected = true;
    run(200U);
    CHECK(has("[EVT] timeout 0x0A2=NO 0x012=NO\r\n"));
}

static void test_bus_state_events(void)
{
    setup();
    run(300U);
    clear_output();
    fake.stats[1].error_passive = true;
    fake.stats[1].tec = 128U;
    run(30U);
    CHECK(count("[BUS] CAN2 state=PASSIVE tec=128 rec=0\r\n") == 1U);
    fake.stats[1].bus_off = true;
    run(30U);
    CHECK(has("[BUS] CAN2 state=BUS-OFF"));
    fake.stats[1].bus_off = false;
    fake.stats[1].error_passive = false;
    fake.stats[1].tec = 0U;
    run(30U);
    CHECK(has("[BUS] CAN2 state=ACTIVE"));
    CHECK(!has("[BUS] CAN1"));
}

static void test_nothing_is_lost_when_uart_is_full(void)
{
    setup();
    run(300U);
    clear_output();
    fake.uart_full = true;
    fake.drop_next_request = true;
    fake.stats[0].error_passive = true;
    fake.input = "SET 5 6\r";
    run(1500U);
    CHECK(fake.out_len == 0U);
    fake.uart_full = false;
    run(20U);
    CHECK(has("[OK] SET b0=0x05 b1=0x06"));
    CHECK(has("[EVT] CAN1 counter gaps=1"));
    CHECK(has("[BUS] CAN1 state=PASSIVE"));
    CHECK(has("[STAT] "));
}

/* ---------- console_format ---------- */

static void test_format_never_overruns_and_always_ends_the_line(void)
{
    static console_data_t data;
    static can_trace_entry_t entry;
    char buffer[CONSOLE_LINE_SIZE + 8U];

    memset(&entry, 0xFF, sizeof(entry));
    entry.node = CAN_PORT_NODE2;
    memset(&data, 0xFF, sizeof(data)); /* Longest possible numbers. */
    data.trace_on = false;
    data.app.tx_timeout = false;
    data.app.arbitration.state = APP_CAN_ARB_PASS;
    data.guard[0].state = CAN_GUARD_GAVE_UP;
    data.guard[1].state = CAN_GUARD_GAVE_UP;
    data.app.counter.status = CAN_COUNTER_GAP;
    data.app.check = (can_response_check_t){false, false, false};
    data.app.has_request = true;
    data.app.has_response = true;
    data.app.request_timeout = true;
    data.app.response_timeout = true;
    data.app.crc_fault = true;
    data.app.response.id = CAN_FRAMES_RESPONSE_ID;
    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        data.node[i].started = true;
        data.node[i].bus_off = true;
        data.node[i].error_passive = true;
    }

    for (size_t size = 4U; size <= CONSOLE_LINE_SIZE; size++) {
        for (uint32_t which = 0U; which < 24U; which++) {
            size_t n = 0U;

            memset(buffer, 0x55, sizeof(buffer));
            switch (which) {
            case 0U: n = console_format_rx(buffer, size, &data); break;
            case 1U: n = console_format_tx(buffer, size, &data); break;
            case 2U: n = console_format_ack(buffer, size, &data); break;
            case 3U: n = console_format_stat(buffer, size, &data); break;
            case 4U: n = console_format_can(buffer, size, &data); break;
            case 5U: n = console_format_counter(buffer, size, &data); break;
            case 6U: n = console_format_timeout(buffer, size, &data); break;
            case 7U: n = console_format_bus(buffer, size, &data, CAN_PORT_NODE2); break;
            case 8U: n = console_format_guard(buffer, size, &data, CAN_PORT_NODE1); break;
            case 9U: n = console_format_arbitration(buffer, size, &data); break;
            case 10U: n = console_format_trace(buffer, size, &entry); break;
            default: n = console_format_status(buffer, size, &data, which - 11U); break;
            }
            if (n == 0U) {
                continue; /* STATUS index past the end. */
            }
            CHECK(n < size);
            CHECK(strlen(buffer) == n);
            CHECK((buffer[n - 2U] == '\r') && (buffer[n - 1U] == '\n'));
            CHECK(buffer[size] == 0x55);
        }
    }

    /* At full size even the longest line must not be cut. */
    for (uint32_t i = 0U; console_format_status(buffer, CONSOLE_LINE_SIZE, &data, i) != 0U; i++) {
        CHECK(strlen(buffer) < (CONSOLE_LINE_SIZE - 1U));
    }
}

static void test_format_rejects_bad_arguments(void)
{
    static console_data_t data;
    char buffer[CONSOLE_LINE_SIZE];

    CHECK(console_format_rx(NULL, 10U, &data) == 0U);
    CHECK(console_format_rx(buffer, 3U, &data) == 0U);
    CHECK(console_format_rx(buffer, sizeof(buffer), NULL) == 0U);
    CHECK(console_format_bus(buffer, sizeof(buffer), &data, CAN_PORT_NODE_COUNT) == 0U);
    CHECK(console_format_status(buffer, sizeof(buffer), &data, 1000U) == 0U);
}

static void test_format_error_totals(void)
{
    static console_data_t data;
    char buffer[CONSOLE_LINE_SIZE];

    data.node[0].bus_errors = 10U;
    data.node[0].tx_errors = 4U;
    data.node[1].bus_errors = 1U;
    data.node[1].tx_errors = 3U; /* TERR may be counted without a bus error. */
    data.node[0].rx_overrun = 2U;
    data.node[1].rx_overrun = 5U;
    data.node[1].bus_off_count = 1U;
    CHECK(console_format_stat(buffer, sizeof(buffer), &data) > 0U);
    CHECK(strcmp(buffer, "[STAT] rx_err=6 tx_err=7 overrun=7 bus_off=1\r\n") == 0);
}

int main(void)
{
    test_parse_set();
    test_parse_set_rejects_bad_values();
    test_parse_other_commands();
    test_line_endings_and_editing();
    test_long_line_is_rejected_then_recovers();
    test_boot_lines();
    test_waiting_lines_without_traffic();
    test_periodic_group_matches_lab_format();
    test_one_line_per_call();
    test_set_command_reaches_the_bus();
    test_invalid_commands_change_nothing();
    test_help_lists_every_command();
    test_status_reports_both_nodes();
    test_commands_are_queued_behind_long_replies();
    test_crc_fault_mode();
    test_parse_test_modes();
    test_trace_prints_every_frame();
    test_trace_backlog_is_printed_after_uart_pressure();
    test_counter_fault_commands();
    test_arbitration_command();
    test_hold_command();
    test_recovery_events_and_command();
    test_stale_values_are_not_shown_as_current();
    test_typed_text_is_echoed();
    test_log_pauses_while_typing();
    test_log_resumes_when_typing_is_abandoned();
    test_log_resumes_when_line_is_deleted();
    test_counter_gap_event();
    test_timeout_event();
    test_bus_state_events();
    test_nothing_is_lost_when_uart_is_full();
    test_format_never_overruns_and_always_ends_the_line();
    test_format_rejects_bad_arguments();
    test_format_error_totals();

    printf("%lu checks, %lu failures\n", (unsigned long)s_checks, (unsigned long)s_failures);
    return (s_failures == 0U) ? 0 : 1;
}
