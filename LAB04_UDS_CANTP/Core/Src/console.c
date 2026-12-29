/**
 * @file  console.c
 * @brief UART console: reads commands, starts Tester transactions, prints state.
 */
#include "console.h"

#include <stddef.h>

#include "adc_port.h"
#include "bus_monitor.h"
#include "can_guard.h"
#include "cli_parser.h"
#include "diag_link.h"
#include "diag_log.h"
#include "rtt_term.h"
#include "ecu_app.h"
#include "tester_app.h"
#include "uart_port.h"

#define MAX_BYTES_PER_RUN (32U)
#define TYPING_HOLD_MS    (10000U) /* Output pause after the last key of an open line. */
#define ECHO_MAX_PER_BYTE (3U)     /* Backspace echoes as "\b \b". */

static cli_line_t s_line;
static uint32_t s_last_input_ms;

static void log_configuration(void)
{
    diag_log("CAN", "CAN1 Tester 500k tx=%03X rx=%03X | CAN2 ECU tx=%03X rx=%03X",
             (unsigned int)DIAG_REQUEST_ID, (unsigned int)DIAG_RESPONSE_ID,
             (unsigned int)DIAG_RESPONSE_ID, (unsigned int)DIAG_REQUEST_ID);
}

static void print_help(void)
{
    static const char *const lines[] = {
        "READ F001           read the ADC; another DID shows the timeout",
        "WRITE MID           write 6 x 00 to DID F002",
        "WRITE LEFT|RIGHT    write 6 x AA or 6 x FF to DID F002",
        "WRITE HEX <12 hex>  write any six bytes, e.g. 112233445566",
        "SECURE              request seed, send key: unlock the ECU",
        "SECURE BAD          send a wrong key: 10 s lockout",
        "LOCK                lock the ECU again (demo only, not UDS)",
        "STATUS              ECU state, F002 and counters",
        "AUTO ON|OFF         read F001 every second",
        "RAW <hex bytes>     send any UDS request, e.g. 22 F0",
        "TEST SN|DROP        wrong SN / missing CF in the next WRITE",
        "RECOVER             retry after bus-off recovery gave up",
        "NRC ON|OFF          ECU answers errors with 7F (default off)",
    };

    diag_log("HELP", "Lab4 UDS/CanTp, build " __DATE__ " " __TIME__);
    log_configuration();
    for (size_t i = 0U; i < (sizeof(lines) / sizeof(lines[0])); i++) {
        diag_log("HELP", "%s", lines[i]);
    }
}

static void print_status(uint32_t now_ms)
{
    const ecu_app_status_t ecu = ecu_app_get_status(now_ms);
    uart_port_stats_t uart = {0};
    char hex[DIAG_LOG_HEX_SIZE(DIAG_DID_CONFIG_SIZE)];

    diag_log("STAT", "ECU %s lockout=%lu ms | F002=%s | NRC %s",
             sec_access_state_text(ecu.security), (unsigned long)ecu.lockout_left_ms,
             diag_log_hex(hex, sizeof(hex), ecu.config, sizeof(ecu.config)),
             ecu.nrc_mode ? "on" : "off");
    diag_log("STAT", "ADC1 %s | periodic READ %s",
             adc_port_is_configured() ? "ready" : "NOT CONFIGURED",
             tester_app_is_auto() ? "on" : "off");
    bus_monitor_report();
    (void)uart_port_get_stats(&uart); /* Cannot fail: the pointer is valid. */
    diag_log("STAT", "UART rx_err=%lu rx_lost=%lu tx_err=%lu log lines lost=%lu | RTT lost=%lu",
             (unsigned long)uart.rx_errors, (unsigned long)uart.rx_dropped,
             (unsigned long)uart.tx_errors, (unsigned long)diag_log_dropped(),
             (unsigned long)rtt_term_dropped());
}

/* ---------- Commands ---------- */

/* Commands that start a transaction on the bus. False for any other command. */
static bool execute_request(const cli_command_t *command, uint32_t now_ms)
{
    app_error_t result = APP_OK;
    bool handled = true;

    switch (command->kind) {
    case CLI_READ:
        result = tester_app_read(command->did, now_ms);
        break;
    case CLI_WRITE:
        result = tester_app_write(command->data, now_ms);
        break;
    case CLI_SECURE:
        result = tester_app_unlock(command->enable, now_ms);
        break;
    case CLI_RAW:
        result = tester_app_raw(command->data, command->length, now_ms);
        break;
    default:
        handled = false;
        break;
    }
    if (result != APP_OK) {
        diag_log("ERR", "request not started, error %u", (unsigned int)result);
    }
    return handled;
}

static void execute_local(const cli_command_t *command, uint32_t now_ms)
{
    switch (command->kind) {
    case CLI_HELP:
        print_help();
        break;
    case CLI_STATUS:
        print_status(now_ms);
        break;
    case CLI_LOCK:
        ecu_app_lock();
        diag_log("OK", "LOCK, ECU is Locked");
        break;
    case CLI_AUTO:
        tester_app_set_auto(command->enable, now_ms);
        diag_log("OK", "periodic READ %s", command->enable ? "on" : "off");
        break;
    case CLI_TEST_SN:
        diag_link_inject(DIAG_LINK_FAULT_WRONG_SN);
        diag_log("OK", "next WRITE gets a wrong SN");
        break;
    case CLI_TEST_DROP:
        diag_link_inject(DIAG_LINK_FAULT_DROP_CF);
        diag_log("OK", "next WRITE loses a CF");
        break;
    case CLI_RECOVER:
        can_guard_restart();
        diag_log("OK", "RECOVER");
        break;
    case CLI_NRC:
        ecu_app_set_nrc_mode(command->enable);
        diag_log("OK", "NRC mode %s", command->enable ? "on" : "off");
        break;
    case CLI_ERR_UNKNOWN:
        diag_log("ERR", "unknown command, type HELP");
        break;
    case CLI_ERR_ARGS:
        diag_log("ERR", "wrong arguments, type HELP");
        break;
    case CLI_ERR_VALUE:
        diag_log("ERR", "hex digits expected: READ 4, WRITE HEX 12, RAW 2 per byte (max %u bytes)",
                 (unsigned int)CAN_TP_PDU_MAX);
        break;
    case CLI_EMPTY:
    default:
        break;
    }
}

static void handle_line(cli_line_status_t status, uint32_t now_ms)
{
    cli_command_t command;

    if (status == CLI_LINE_TOO_LONG) {
        diag_log("ERR", "line too long");
    } else if ((status == CLI_LINE_READY) && (cli_parse(s_line.text, &command) == APP_OK)) {
        if (!execute_request(&command, now_ms)) {
            execute_local(&command, now_ms);
        }
    } else {
        /* Line not finished yet. */
    }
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
    } else if (s_line.length > length_before) {
        length = 1U;
    } else if (s_line.length < length_before) {
        text[0] = '\b';
        text[1] = ' ';
        text[2] = '\b';
        length = ECHO_MAX_PER_BYTE;
    } else {
        /* Ignored byte. */
    }

    if (length > 0U) {
        (void)uart_port_write(text, length);
        (void)rtt_term_write(text, length);
    }
}

/* ---------- Main loop ---------- */

void console_init(void)
{
    s_line = (cli_line_t){0};
    diag_log("BOOT", "Lab4 UDS/CanTp | UART=115200-8-N-1");
    log_configuration();
    diag_log("SEC", "ECU starts Locked");
    if (!adc_port_is_configured()) {
        diag_log("ADC", "ADC1 NOT CONFIGURED in CubeMX, READ F001 will time out");
    }
    diag_log("INFO", "type HELP for commands");
}

void console_process(uint32_t now_ms)
{
    uint8_t byte;

    uart_port_poll();
    for (uint32_t i = 0U; (i < MAX_BYTES_PER_RUN) && !tester_app_is_busy(); i++) {
        /* The UART first; the terminal over the ST-Link when the UART is idle. */
        if ((uart_port_read(&byte) != APP_OK) && (rtt_term_read(&byte) != APP_OK)) {
            return;
        }

        const uint8_t length_before = s_line.length;
        const cli_line_status_t status = cli_line_feed(&s_line, byte);

        s_last_input_ms = now_ms;
        echo(byte, length_before, status);
        handle_line(status, now_ms);
    }
}

bool console_is_typing(uint32_t now_ms)
{
    return (s_line.length > 0U) && ((uint32_t)(now_ms - s_last_input_ms) < TYPING_HOLD_MS);
}
