/**
 * @file  board.h
 * @brief Everything the boot manager and the application need from the chip,
 *        besides the UART and the Flash.
 */
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "flash_map.h"

/** @brief Milliseconds since the start of this program. */
uint32_t board_now_ms(void);

/** @brief Cause of the last reset ("POR", "PIN", "SOFT", "IWDG", ...). Clears the flags. */
const char *board_take_reset_cause(void);

/** @brief Key "User" (PA1) held down: the boot manager stays in recovery mode. */
bool board_recovery_key_pressed(void);

/** @brief LED1 = slot A runs, LED2 = slot B runs, LED3 = not confirmed or recovery. */
void board_show(fw_slot_t running, bool pending);

/** @brief Slot this program runs from, taken from the vector table address. */
fw_slot_t board_running_slot(void);

/** @brief Configured core clock in Hz. */
uint32_t board_clock_hz(void);

/** @brief Start the independent watchdog (about 8 s). It cannot be stopped again. */
void board_watchdog_start(void);

/** @brief Tell the watchdog that the program is alive. Harmless if it is not running. */
void board_watchdog_refresh(void);

/** @brief Send the rest of the log, then reset the chip. */
void board_reset(void);

/**
 * @brief Send the rest of the log, undo the hardware set-up and start an image.
 *
 * @param vectors Address of a vector table that fw_image_check() accepted.
 */
void board_start_image(uint32_t vectors);

#endif /* BOARD_H */
