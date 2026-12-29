/**
 * @file  flash_port.h
 * @brief Erase, write and read the parts of the Flash an update may touch.
 *
 * The areas are named, not addressed: the boot manager and the option bytes are
 * not in the list, so no caller can damage them, whatever a command contains.
 *
 * The CPU stops while the Flash is busy (about 1 s for a slot). The sender must
 * therefore wait for the answer before it sends the next line.
 */
#ifndef FLASH_PORT_H
#define FLASH_PORT_H

#include <stdint.h>

#include "app_error.h"

typedef enum {
    FLASH_AREA_META0 = 0,
    FLASH_AREA_META1,
    FLASH_AREA_SLOT_A,
    FLASH_AREA_SLOT_B,
    FLASH_AREA_COUNT
} flash_area_t;

/** @brief Size of an area in bytes, 0 for a bad value. */
uint32_t flash_port_size(flash_area_t area);

/** @brief Memory-mapped content of an area. NULL for a bad value. */
const uint8_t *flash_port_data(flash_area_t area);

/** @brief Erase a whole area. */
app_error_t flash_port_erase(flash_area_t area);

/**
 * @brief Program erased Flash and read it back.
 *
 * @param offset Multiple of 4.
 * @param length Multiple of 4; the range must lie inside the area.
 * @return APP_OK, APP_ERR_PARAM or APP_ERR_HAL.
 */
app_error_t flash_port_write(flash_area_t area, uint32_t offset, const uint8_t *data,
                             uint32_t length);

#endif /* FLASH_PORT_H */
