/**
 * @file  fw_image.h
 * @brief Image format and all checks before an image may run. Pure logic.
 *
 * An image file is the header (512 bytes) followed by the program, which starts
 * with its vector table. Tools/make_image.py builds it from the .bin file.
 */
#ifndef FW_IMAGE_H
#define FW_IMAGE_H

#include <stdbool.h>
#include <stdint.h>

#include "flash_map.h"
#include "fw_reason.h"

#define FW_IMAGE_MAGIC          (0x35424C46UL) /* "FLB5" */
#define FW_IMAGE_HEADER_VERSION (1U)
#define FW_IMAGE_SIGNATURE_SIZE (16U)
#define FW_IMAGE_MIN_SIZE       (FLASH_MAP_HEADER_SIZE + 0x200UL)

/* Behaviour of the demo application, to test the rollback with the same program. */
#define FW_IMAGE_FLAG_SELFTEST_FAIL (1UL << 0U)
#define FW_IMAGE_FLAG_HANG          (1UL << 1U) /* Stops at once: found by the watchdog. */

/** Little endian, no padding; the rest of the 512 bytes is 0xFF. */
typedef struct {
    uint32_t magic;
    uint32_t header_crc; /**< Of all fields below. In front of them on purpose: behind
                              them it would give every version the same CRC of the file. */
    uint16_t header_version;
    uint16_t header_size;
    uint32_t load_address; /**< Start of the slot this program was linked for. */
    uint32_t fw_version;
    uint32_t payload_size; /**< Without the header. */
    uint32_t payload_crc;
    uint32_t flags;
    uint8_t signature[FW_IMAGE_SIGNATURE_SIZE];
} fw_image_header_t;

/** Result of every step; a step after a failed one is not done and stays false. */
typedef struct {
    bool header_ok;
    bool size_ok;
    bool crc_ok;
    bool vector_ok;
    bool signature_ok;
    fw_reason_t reason; /**< First failure, FW_REASON_NONE if the image may run. */
} fw_image_report_t;

/**
 * @brief Check an image completely.
 *
 * @param image Content of the slot, FLASH_MAP_SLOT_SIZE bytes.
 * @param slot  Slot it lies in; an image linked for the other one is refused.
 */
fw_image_report_t fw_image_check(const uint8_t *image, fw_slot_t slot);

/** @brief CRC the field header_crc must have. */
uint32_t fw_image_header_crc(const fw_image_header_t *header);

/** @brief Copy the header out of an image, without any check. */
fw_image_header_t fw_image_header(const uint8_t *image);

/**
 * @brief STUB of a signature check for the lab. This is NOT cryptography.
 *
 * It accepts one fixed text, so the ACCEPT and REJECT branches can be tested. A
 * product would check an asymmetric signature of the image with a public key.
 */
bool fw_image_verify_signature_stub(const uint8_t *image, uint32_t size,
                                    const uint8_t signature[FW_IMAGE_SIGNATURE_SIZE]);

#endif /* FW_IMAGE_H */
