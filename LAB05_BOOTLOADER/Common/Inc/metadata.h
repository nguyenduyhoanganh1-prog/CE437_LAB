/* What the boot manager must remember, as a journal in two Flash sectors.
 *
 * Every change appends a new record with a higher counter and its own CRC. The
 * newest record with a correct CRC counts. When a sector is full, the other one
 * is erased and gets the next record; the old sector stays valid until then. So a
 * power failure at any moment leaves the last complete record. */
#ifndef METADATA_H
#define METADATA_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "flash_map.h"
#include "fw_reason.h"

typedef enum {
    FW_STATE_IDLE = 0,
    FW_STATE_RECEIVING,
    FW_STATE_VERIFIED,
    FW_STATE_PENDING,
    FW_STATE_CONFIRMED,
    FW_STATE_ROLLBACK,
    FW_STATE_COUNT
} fw_state_t;

typedef struct {
    fw_state_t state;
    fw_slot_t active;
    fw_slot_t candidate;
    uint32_t attempt;
    fw_reason_t reason;
    uint32_t boot_version;
    uint32_t version[FW_SLOT_COUNT];
    uint32_t counter;
} metadata_t;

/* Find the newest valid record. Call once before metadata_save(). */
bool metadata_load(metadata_t *metadata);

/* Append a record. The counter in @p metadata is increased. */
app_error_t metadata_save(metadata_t *metadata);

/* True while both sectors are erased (new device). */
bool metadata_is_blank(void);

/* LAB ONLY: destroy records, to test the recovery after the next reset. */
app_error_t metadata_damage(bool all);

/* Text for the log. */
const char *fw_state_name(fw_state_t state);

#endif /* METADATA_H */
