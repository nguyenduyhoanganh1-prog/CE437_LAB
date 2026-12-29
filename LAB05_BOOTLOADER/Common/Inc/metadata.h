/**
 * @file  metadata.h
 * @brief What the boot manager must remember, as a journal in two Flash sectors.
 *
 * Every change appends a new record with a higher counter and its own CRC. The
 * newest record with a correct CRC counts. When a sector is full, the other one
 * is erased and gets the next record; the old sector stays valid until then. So a
 * power failure at any moment leaves the last complete record.
 */
#ifndef METADATA_H
#define METADATA_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "flash_map.h"
#include "fw_reason.h"

typedef enum {
    FW_STATE_IDLE = 0,  /**< No confirmed application. */
    FW_STATE_RECEIVING, /**< The candidate slot is erased or incomplete. */
    FW_STATE_VERIFIED,  /**< All checks passed, not released for the boot manager. */
    FW_STATE_PENDING,   /**< The boot manager tries the candidate. */
    FW_STATE_CONFIRMED, /**< The active image is good. */
    FW_STATE_ROLLBACK,  /**< The candidate was given up, the active image runs. */
    FW_STATE_COUNT
} fw_state_t;

typedef struct {
    fw_state_t state;
    fw_slot_t active;      /**< Last confirmed image, FW_SLOT_NONE if there is none. */
    fw_slot_t candidate;   /**< Image being received or tried. */
    uint32_t attempt;      /**< Starts of the candidate so far. */
    fw_reason_t reason;    /**< Of the last change. */
    uint32_t boot_version; /**< Written by the boot manager, shown by INFO. */
    uint32_t version[FW_SLOT_COUNT]; /**< Confirmed version, 0 = do not fall back to it. */
    uint32_t counter;      /**< Number of the record, set by metadata_save(). */
} metadata_t;

/**
 * @brief Find the newest valid record. Call once before metadata_save().
 *
 * @return false if there is none; @p metadata then describes an empty device.
 */
bool metadata_load(metadata_t *metadata);

/**
 * @brief Append a record. The counter in @p metadata is increased.
 *
 * @return APP_OK, APP_ERR_PARAM or APP_ERR_HAL (the old record is still valid).
 */
app_error_t metadata_save(metadata_t *metadata);

/** @brief True while both sectors are erased (new device). */
bool metadata_is_blank(void);

/**
 * @brief LAB ONLY: destroy records, to test the recovery after the next reset.
 *
 * @param all false: only the newest record; true: every record.
 */
app_error_t metadata_damage(bool all);

/** @brief Text for the log. */
const char *fw_state_name(fw_state_t state);

#endif /* METADATA_H */
