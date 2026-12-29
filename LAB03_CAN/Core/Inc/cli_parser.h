/* Line assembly and command parsing. Pure logic, no hardware.
 *
 * Commands (not case sensitive), values 0..255 in decimal or 0x.. hexadecimal:
 *   SET <v0> <v1> | STATUS | HELP | TRACE ON|OFF | RECOVER
 *   TEST CRC ON|OFF | TEST CTR REPEAT | TEST CTR SKIP <n> | TEST CTR LOSE <n>
 *   TEST ARB | TEST HOLD */
#ifndef CLI_PARSER_H
#define CLI_PARSER_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"

#define CLI_LINE_SIZE (48U) /* Including the terminating NUL. */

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
    CLI_STATUS,
    CLI_SET,
    CLI_TRACE,
    CLI_RECOVER,
    CLI_TEST_CRC,
    CLI_TEST_CTR_REPEAT,
    CLI_TEST_CTR_SKIP,
    CLI_TEST_CTR_LOSE,
    CLI_TEST_ARB,
    CLI_TEST_HOLD,
    CLI_ERR_UNKNOWN,
    CLI_ERR_ARGS,
    CLI_ERR_VALUE
} cli_kind_t;

typedef struct {
    cli_kind_t kind;
    uint8_t value0;
    uint8_t value1;
    bool enable;
} cli_command_t;

/* Add one received byte. CR or LF ends a line, backspace deletes.
 *
 * After CLI_LINE_READY the text stays valid until the next call. */
cli_line_status_t cli_line_feed(cli_line_t *line, uint8_t byte);

/* Parse one NUL-terminated line. Syntax problems are reported in kind. */
app_error_t cli_parse(const char *text, cli_command_t *command);

#endif /* CLI_PARSER_H */
