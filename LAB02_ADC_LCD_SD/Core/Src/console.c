/**
 * @file  console.c
 * @brief Commands typed in the UART terminal, one per line.
 */
#include "console.h"

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "app_error.h"
#include "diag_log.h"
#include "lab2_app.h"
#include "perf.h"
#include "rtt_term.h"
#include "storage_port.h"
#include "uart_port.h"

#define LINE_SIZE      (24U)
#define DECIMAL        (10)
#define CHAR_BACKSPACE (0x08U)
#define CHAR_DELETE    (0x7FU)

typedef struct {
    const char *name;
    app_error_t (*run)(uint32_t value);
} number_command_t;

typedef struct {
    const char *name;
    void (*run)(void);
} plain_command_t;

static char s_line[LINE_SIZE];
static size_t s_length;
static bool s_too_long;

static app_error_t set_trace(uint32_t value)
{
    if (value > 1U) {
        return APP_ERR_PARAM;
    }
    lab2_app_set_trace(value == 1U);
    return APP_OK;
}

static void show_help(void)
{
    diag_log("HELP", "STATUS | PERF | PERF CLR | LOAD 0..500 | N 4,8,16 | HYST 0..400");
    diag_log("HELP", "TRACE 0,1 | SYNC 1..1000 | STOP | START");
}

static const plain_command_t s_plain[] = {
    {"HELP", show_help},           {"STATUS", lab2_app_log_status}, {"PERF", lab2_app_log_perf},
    {"PERF CLR", perf_clear},      {"STOP", storage_port_stop},     {"START", storage_port_restart},
};

static const number_command_t s_number[] = {
    {"LOAD", lab2_app_set_load},       {"N", lab2_app_set_window},
    {"HYST", lab2_app_set_hysteresis}, {"TRACE", set_trace},
    {"SYNC", storage_port_set_sync},
};

/* "LOAD 120": the name, one blank and only digits. */
static bool run_number(const number_command_t *command)
{
    const size_t length = strlen(command->name);
    unsigned long value;
    char *end;

    if ((strncmp(s_line, command->name, length) != 0) || (s_line[length] != ' ') ||
        (isdigit((unsigned char)s_line[length + 1U]) == 0)) {
        return false;
    }
    value = strtoul(&s_line[length + 1U], &end, DECIMAL);
    if (*end != '\0') {
        return false;
    }
    diag_log("CMD", "%s: %s", s_line, (command->run((uint32_t)value) == APP_OK) ? "OK" : "bad value");
    return true;
}

static void run_line(void)
{
    for (size_t i = 0U; i < (sizeof(s_plain) / sizeof(s_plain[0])); i++) {
        if (strcmp(s_line, s_plain[i].name) == 0) {
            diag_log("CMD", "%s", s_line);
            s_plain[i].run();
            return;
        }
    }
    for (size_t i = 0U; i < (sizeof(s_number) / sizeof(s_number[0])); i++) {
        if (run_number(&s_number[i])) {
            return;
        }
    }
    diag_log("CMD", "unknown command, type HELP");
}

static void take_byte(uint8_t byte)
{
    if ((byte == (uint8_t)'\r') || (byte == (uint8_t)'\n')) {
        if (s_too_long) {
            diag_log("CMD", "line too long");
        } else if (s_length > 0U) {
            s_line[s_length] = '\0';
            run_line();
        }
        s_length = 0U;
        s_too_long = false;
    } else if ((byte == CHAR_BACKSPACE) || (byte == CHAR_DELETE)) {
        s_length -= (s_length > 0U) ? 1U : 0U;
    } else if (s_length < (LINE_SIZE - 1U)) {
        s_line[s_length] = (char)toupper(byte);
        s_length++;
    } else {
        s_too_long = true;
    }
}

void console_init(void)
{
    s_length = 0U;
    s_too_long = false;
}

void console_process(void)
{
    uint8_t byte;

    while ((uart_port_read(&byte) == APP_OK) || (rtt_term_read(&byte) == APP_OK)) {
        take_byte(byte);
    }
}
