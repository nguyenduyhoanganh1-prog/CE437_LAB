/* Everything the boot manager and the application need from the chip,
 *        besides the UART and the Flash. */
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "flash_map.h"

/* Milliseconds since the start of this program. */
uint32_t board_now_ms(void);

/* Cause of the last reset ("POR", "PIN", "SOFT", "IWDG", ...). Clears the flags. */
const char *board_take_reset_cause(void);

/* Key "User" (PA1) held down: the boot manager stays in recovery mode. */
bool board_recovery_key_pressed(void);

/* LED1 = slot A runs, LED2 = slot B runs, LED3 = not confirmed or recovery. */
void board_show(fw_slot_t running, bool pending);

/* Slot this program runs from, taken from the vector table address. */
fw_slot_t board_running_slot(void);

/* Configured core clock in Hz. */
uint32_t board_clock_hz(void);

/* Start the independent watchdog (about 8 s). It cannot be stopped again. */
void board_watchdog_start(void);

/* Tell the watchdog that the program is alive. Harmless if it is not running. */
void board_watchdog_refresh(void);

/* Send the rest of the log, then reset the chip. */
void board_reset(void);

/* Send the rest of the log, undo the hardware set-up and start an image. */
void board_start_image(uint32_t vectors);

#endif /* BOARD_H */
