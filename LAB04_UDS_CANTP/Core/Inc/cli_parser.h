/**
 * @file  cli_parser.h
 * @brief Line assembly and command parsing. Pure logic, no hardware.
 *
 * Commands (not case sensitive):
 *   HELP | READ <did> | WRITE MID|LEFT|RIGHT | WRITE HEX <12 hex digits>
 *   SECURE [BAD] | LOCK | STATUS | AUTO ON|OFF | RAW <hex bytes>
 *   TEST SN|DROP | RECOVER | NRC ON|OFF
 */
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
    CLI_LINE_PENDING = 0, /**< Line not finished yet. */
    CLI_LINE_READY,       /**< text holds a complete line. */
    CLI_LINE_TOO_LONG     /**< Line ended but did not fit; it was discarded. */
} cli_line_status_t;

/** Zero-initialize before first use. */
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
    CLI_NRC, /**< Extension: ECU sends negative responses (enable) or stays silent. */
    CLI_ERR_UNKNOWN, /**< Unknown command word. */
    CLI_ERR_ARGS,    /**< Missing, extra or unknown argument. */
    CLI_ERR_VALUE    /**< Not hexadecimal, or the wrong number of digits. */
} cli_kind_t;

typedef struct {
    cli_kind_t kind;
    uint16_t did;                 /**< CLI_READ. */
    uint8_t data[CAN_TP_PDU_MAX]; /**< CLI_WRITE: six bytes. CLI_RAW: length bytes. */
    uint8_t length;
    bool enable; /**< CLI_AUTO, CLI_NRC: on. CLI_SECURE: use a wrong key. */
} cli_command_t;

/**
 * @brief Add one received byte. CR or LF ends a line, backspace deletes.
 *
 * After CLI_LINE_READY the text stays valid until the next call.
 */
cli_line_status_t cli_line_feed(cli_line_t *line, uint8_t byte);

/**
 * @brief Parse one NUL-terminated line. Syntax problems are reported in kind.
 *
 * @return APP_OK, or APP_ERR_PARAM on NULL.
 */
app_error_t cli_parse(const char *text, cli_command_t *command);

#endif /* CLI_PARSER_H */
