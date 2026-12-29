/**
 * @file  fw_image.c
 * @brief All checks before an image may run.
 */
#include "fw_image.h"

#include <stddef.h>
#include <string.h>

#include "crc32.h"

#define THUMB_BIT       (1U)
#define STACK_ALIGNMENT (8U)

_Static_assert(sizeof(fw_image_header_t) == 48U, "Tools/make_image.py uses the same layout");
_Static_assert((FLASH_MAP_SLOT_A_ADDRESS % FLASH_MAP_HEADER_SIZE) == 0U, "Bad VTOR alignment");
_Static_assert((FLASH_MAP_SLOT_B_ADDRESS % FLASH_MAP_HEADER_SIZE) == 0U, "Bad VTOR alignment");

static const uint8_t s_demo_signature[FW_IMAGE_SIGNATURE_SIZE] = "CE437-LAB5-DEMO"; /* Public. */

fw_image_header_t fw_image_header(const uint8_t *image)
{
    fw_image_header_t header;

    (void)memcpy(&header, image, sizeof(header));
    return header;
}

uint32_t fw_image_header_crc(const fw_image_header_t *header)
{
    const size_t start = offsetof(fw_image_header_t, header_version);

    return crc32_update(0U, &((const uint8_t *)header)[start], sizeof(*header) - start);
}

bool fw_image_verify_signature_stub(const uint8_t *image, uint32_t size,
                                    const uint8_t signature[FW_IMAGE_SIGNATURE_SIZE])
{
    (void)image; /* A real check would hash these bytes. */
    (void)size;
    return (memcmp(signature, s_demo_signature, sizeof(s_demo_signature)) == 0);
}

static bool header_is_valid(const fw_image_header_t *header, fw_slot_t slot)
{
    return (header->magic == FW_IMAGE_MAGIC) &&
           (header->header_crc == fw_image_header_crc(header)) &&
           (header->header_version == FW_IMAGE_HEADER_VERSION) &&
           (header->header_size == FLASH_MAP_HEADER_SIZE) &&
           (header->load_address == flash_map_slot_address(slot));
}

static bool size_is_valid(uint32_t payload_size)
{
    return (payload_size >= (FW_IMAGE_MIN_SIZE - FLASH_MAP_HEADER_SIZE)) &&
           (payload_size <= (FLASH_MAP_SLOT_SIZE - FLASH_MAP_HEADER_SIZE)) &&
           ((payload_size % sizeof(uint32_t)) == 0U);
}

/* A wrong stack pointer or entry point would crash before any error handling. */
static bool vectors_are_valid(const uint8_t *payload, uint32_t payload_size, fw_slot_t slot)
{
    const uint32_t start = flash_map_slot_address(slot) + FLASH_MAP_HEADER_SIZE;
    uint32_t vectors[2]; /* Initial stack pointer, reset handler. */
    uint32_t entry;

    (void)memcpy(vectors, payload, sizeof(vectors));
    entry = vectors[1] & ~THUMB_BIT;
    return (vectors[0] > FLASH_MAP_RAM_START) && (vectors[0] <= FLASH_MAP_RAM_END) &&
           ((vectors[0] % STACK_ALIGNMENT) == 0U) && ((vectors[1] & THUMB_BIT) != 0U) &&
           (entry >= (start + sizeof(vectors))) && (entry < (start + payload_size));
}

fw_image_report_t fw_image_check(const uint8_t *image, fw_slot_t slot)
{
    fw_image_report_t report = {.reason = FW_REASON_HEADER};
    const uint8_t *payload;
    fw_image_header_t header;

    if ((image == NULL) || ((uint32_t)slot >= (uint32_t)FW_SLOT_COUNT)) {
        return report;
    }
    header = fw_image_header(image);
    payload = &image[FLASH_MAP_HEADER_SIZE];

    report.header_ok = header_is_valid(&header, slot);
    if (!report.header_ok) {
        return report;
    }
    report.reason = FW_REASON_SIZE;
    report.size_ok = size_is_valid(header.payload_size);
    if (!report.size_ok) {
        return report;
    }
    report.reason = FW_REASON_CRC;
    report.crc_ok = (crc32_update(0U, payload, header.payload_size) == header.payload_crc);
    if (!report.crc_ok) {
        return report;
    }
    report.reason = FW_REASON_VECTOR;
    report.vector_ok = vectors_are_valid(payload, header.payload_size, slot);
    if (!report.vector_ok) {
        return report;
    }
    report.reason = FW_REASON_SIGNATURE;
    report.signature_ok =
        fw_image_verify_signature_stub(payload, header.payload_size, header.signature);
    if (report.signature_ok) {
        report.reason = FW_REASON_NONE;
    }
    return report;
}
