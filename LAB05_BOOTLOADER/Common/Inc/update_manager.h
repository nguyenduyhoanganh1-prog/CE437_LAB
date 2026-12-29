/* Receives an image into the free slot and moves it through the states.
 *
 *   IDLE/CONFIRMED/ROLLBACK --BEGIN--> RECEIVING --END--> VERIFIED --> PENDING
 *   PENDING --(reset, self-test, CONFIRM)--> CONFIRMED
 *   RECEIVING --ABORT, time-out, bad image, reset--> CONFIRMED (IDLE without an image)
 *   PENDING --(self-test failed, damaged, not confirmed in 3 starts)--> ROLLBACK
 *
 * It only ever erases the slot that neither runs nor is the active one. Every
 * state change is stored first and then logged. No parsing here: update_cli does it. */
#ifndef UPDATE_MANAGER_H
#define UPDATE_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

#include "flash_map.h"
#include "fw_image.h"
#include "fw_reason.h"
#include "metadata.h"

#define UPDATE_BLOCK_SIZE    (64U)
#define UPDATE_TIMEOUT_MS    (15000U)
#define UPDATE_CONFIRM_TOKEN "LAB5" /* Printed by HELP: guards against typing errors only. */

typedef struct {
    metadata_t metadata;
    fw_slot_t running;
    fw_slot_t target;
    uint32_t version;
    uint32_t size;
    uint32_t crc;
    uint32_t received;
    uint32_t next_sequence;
    bool selftest_passed;
} update_status_t;

/* Load the metadata. @p running is the slot this program runs from. */
void update_init(fw_slot_t running);

/* Open a session and erase the target slot (about 1 s, the CPU stops). */
fw_reason_t update_begin(uint32_t version, uint32_t size, uint32_t crc, bool force,
                         uint32_t now_ms);

/* Store one block. A refused block changes nothing, the session goes on. */
fw_reason_t update_data(uint32_t sequence, uint32_t offset, const uint8_t *data, uint32_t length,
                        uint32_t now_ms);

/* Check the image and release it for the boot manager.
 *
 * INCOMPLETE keeps the session open; every other failure ends it. */
fw_reason_t update_end(fw_image_report_t *report);

/* Give up the session, or an image that waits for the reset. */
fw_reason_t update_abort(void);

/* Accept the running image for good. Needs a passed self-test and the token. */
fw_reason_t update_confirm(const char *token);

/* Result of the self-test. A failure of a PENDING image is stored for the boot manager. */
void update_set_selftest(bool passed);

/* End a session that has been silent for too long. Call in the main loop. */
void update_poll(uint32_t now_ms);

/* Everything INFO and STATUS print. */
const update_status_t *update_status(void);

#endif /* UPDATE_MANAGER_H */
