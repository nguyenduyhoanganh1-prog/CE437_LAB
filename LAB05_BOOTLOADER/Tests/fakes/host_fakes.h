/**
 * @file  host_fakes.h
 * @brief Flash, board and UART of the host tests. NOT part of the firmware.
 */
#ifndef HOST_FAKES_H
#define HOST_FAKES_H

#include <stdbool.h>
#include <stdint.h>

#include "flash_map.h"
#include "flash_port.h"

#define FAKE_NO_CUT (UINT32_MAX)
#define FAKE_ERASE_MS (20U) /* The clock goes on during an erase, as on the kit. */

/* Flash: programming only clears bits; one operation = one word or one erase. */
void fake_flash_reset(void);                     /* All erased, no power cut planned. */
uint8_t *fake_flash_data(flash_area_t area);     /* To damage bytes directly. */
void fake_flash_cut_after(uint32_t operations);  /* The power fails after that many. */
bool fake_flash_power_failed(void);
uint32_t fake_flash_operations(void);            /* Done since fake_flash_cut_after(). */
uint32_t fake_flash_erases(flash_area_t area);

/* Board. */
extern uint32_t g_fake_now_ms;
extern const char *g_fake_reset_cause;
extern bool g_fake_key;
extern bool g_fake_reset;        /* board_reset() was called. */
extern bool g_fake_watchdog;
extern uint32_t g_fake_started;  /* Vector address, 0 = none. */
extern fw_slot_t g_fake_running;

/* UART: this text arrives, and the main loop reads it. */
void fake_uart_type(const char *text);

/* Log. */
extern char g_fake_log[];
extern bool g_fake_echo;
void fake_log_clear(void);
bool fake_log_has(const char *text);

/** Build a complete image. Returns the file size. */
uint32_t fake_image(uint8_t *image, fw_slot_t slot, uint32_t version, uint32_t payload_size,
                    uint32_t flags);
/** Repair the CRC fields after a field was changed on purpose. */
void fake_image_seal(uint8_t *image);

#endif /* HOST_FAKES_H */
