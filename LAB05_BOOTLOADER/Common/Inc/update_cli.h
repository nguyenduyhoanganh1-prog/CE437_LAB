/**
 * @file  update_cli.h
 * @brief Command line of the update protocol: parsing and answers, no Flash access.
 *
 *   HELP | INFO | STATUS | BEGIN version size crc32 [FORCE] | DATA seq offset hex...
 *   END | ABORT | CONFIRM token | RESET | FAULT META [ALL]
 */
#ifndef UPDATE_CLI_H
#define UPDATE_CLI_H

#include <stdbool.h>
#include <stdint.h>

/** Longest command: "DATA", two numbers and 64 bytes as hex digits, plus reserve. */
#define UPDATE_CLI_LINE_SIZE (176U)

/** @brief Commands of the program itself. Returns false if it does not know the word. */
typedef bool (*update_cli_extra_t)(const char *command);

/** @brief Clear the line buffer. @p extra may be NULL. */
void update_cli_init(update_cli_extra_t extra);

/** @brief Take one received character; a complete line is executed at once. */
void update_cli_feed(char character, uint32_t now_ms);

/** @brief Read everything that came in over the UART and the ST-Link terminal. */
void update_cli_poll(uint32_t now_ms);

#endif /* UPDATE_CLI_H */
