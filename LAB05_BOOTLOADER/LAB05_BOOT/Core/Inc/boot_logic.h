/* Which image starts? Pure logic: no Flash, no log, no jump. */
#ifndef BOOT_LOGIC_H
#define BOOT_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#include "flash_map.h"
#include "fw_image.h"
#include "metadata.h"

#define BOOT_LOGIC_MAX_ATTEMPTS (3U)

typedef struct {
    const metadata_t *metadata;
    bool has_metadata;
    bool is_blank;
    bool image_valid[FW_SLOT_COUNT];
    uint32_t image_version[FW_SLOT_COUNT];
} boot_input_t;

typedef struct {
    fw_slot_t slot;
    bool rollback;
    bool store;
    metadata_t metadata;
} boot_decision_t;

/* Decide. The caller saves the metadata and starts the image. */
boot_decision_t boot_logic_decide(const boot_input_t *input);

#endif /* BOOT_LOGIC_H */
