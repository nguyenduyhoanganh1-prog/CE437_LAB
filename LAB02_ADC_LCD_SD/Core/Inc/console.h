/**
 * @file  console.h
 * @brief Commands typed in the UART terminal, one per line.
 *
 *   HELP            list of commands
 *   STATUS          one [STAT] line
 *   PERF [CLR]      execution times, or clear them
 *   LOAD ms         slow down the main loop, 0..500 ms per record (test T8)
 *   N 4|8|16        length of the moving average
 *   HYST mV         hysteresis, 0 = off
 *   TRACE 0|1       raw value and three averages of CH0, every 20 ms
 *   SYNC rows       rows between two f_sync()
 *   STOP / START    close the file before removing the card / open it again
 */
#ifndef CONSOLE_H
#define CONSOLE_H

/** @brief Forget a half-typed line. */
void console_init(void);

/** @brief Read the received bytes and run complete lines. Never waits. */
void console_process(void);

#endif /* CONSOLE_H */
