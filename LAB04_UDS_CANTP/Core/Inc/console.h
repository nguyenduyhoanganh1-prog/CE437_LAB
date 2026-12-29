/**
 * @file  console.h
 * @brief UART console: reads commands, starts Tester transactions, prints state.
 *
 * Typed text is echoed. While a transaction runs, further commands wait in the
 * UART buffer, so a pasted list of commands is executed one after another.
 */
#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdbool.h>
#include <stdint.h>

/** @brief Print the start-up lines. Call last, after all other modules. */
void console_init(void);

/** @brief Run one non-blocking step. Call from the main loop. */
void console_process(uint32_t now_ms);

/** @brief True while a command is being typed; periodic output should wait. */
bool console_is_typing(uint32_t now_ms);

#endif /* CONSOLE_H */
