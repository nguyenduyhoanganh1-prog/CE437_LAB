/* Line assembly and command parsing. Pure logic, no hardware.
 *
 * Commands (not case sensitive):
 *   HELP | READ <did> | WRITE MID|LEFT|RIGHT | WRITE HEX <12 hex digits>
 *   SECURE [BAD] | LOCK | STATUS | AUTO ON|OFF | RAW <hex bytes>
 *   TEST SN|DROP | RECOVER | NRC ON|OFF */
#ifndef CLI_PARSER_H
#define CLI_PARSER_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "can_tp.h"
#include "diag_config.h"

/* Including the terminating NUL; "RAW " plus the longest message as "AA BB ..". */
#define CLI_LINE_SIZE ((CAN_TP_PDU_MAX * 3U) + 8U)

typedef enum {
    CLI_LINE_PENDING = 0,
    CLI_LINE_READY,
    CLI_LINE_TOO_LONG
} cli_line_status_t;

/* Zero-initialize before first use. */
typedef struct {
    char text[CLI_LINE_SIZE];
    uint8_t length;
    bool overflow;
} cli_line_t;

typedef enum {
    CLI_EMPTY = 0,
    CLI_HELP,
    CLI_READ,
    CLI_WRITE,
    CLI_SECURE,
    CLI_LOCK,
    CLI_STATUS,
    CLI_AUTO,
    CLI_RAW,
    CLI_TEST_SN,
    CLI_TEST_DROP,
    CLI_RECOVER,
    CLI_NRC,
    CLI_ERR_UNKNOWN,
    CLI_ERR_ARGS,
    CLI_ERR_VALUE
} cli_kind_t;

typedef struct {
    cli_kind_t kind;
    uint16_t did;
    uint8_t data[CAN_TP_PDU_MAX];
    uint8_t length;
    bool enable;
} cli_command_t;

/* Add one received byte. CR or LF ends a line, backspace deletes.
 *
 * After CLI_LINE_READY the text stays valid until the next call. */
cli_line_status_t cli_line_feed(cli_line_t *line, uint8_t byte);

/* Parse one NUL-terminated line. Syntax problems are reported in kind. */
app_error_t cli_parse(const char *text, cli_command_t *command);

#endif /* CLI_PARSER_H */
