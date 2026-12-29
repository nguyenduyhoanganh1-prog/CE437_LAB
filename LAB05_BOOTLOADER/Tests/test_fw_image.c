/** @file test_fw_image.c  Host tests: CRC-32 and every single image check. */
#include <string.h>

#include "check.h"
#include "crc32.h"
#include "fw_image.h"
#include "host_fakes.h"

static uint8_t s_image[FLASH_MAP_SLOT_SIZE];

static fw_reason_t reason_of(fw_slot_t slot) { return fw_image_check(s_image, slot).reason; }

static void set_field(size_t offset, uint32_t value)
{
    (void)memcpy(&s_image[offset], &value, sizeof(value));
    fake_image_seal(s_image);
}

static void test_crc_matches_the_standard(void)
{
    const uint8_t text[] = "123456789";

    CHECK(crc32_update(0U, text, 9U) == 0xCBF43926U);
    CHECK(crc32_update(crc32_update(0U, text, 4U), &text[4], 5U) == 0xCBF43926U);
    CHECK(crc32_update(0U, text, 0U) == 0U);
}

static void test_good_images_are_accepted(void)
{
    (void)fake_image(s_image, FW_SLOT_A, 1U, 0x200U, 0U); /* Smallest. */
    CHECK(reason_of(FW_SLOT_A) == FW_REASON_NONE);
    CHECK(reason_of(FW_SLOT_B) == FW_REASON_HEADER); /* Linked for the other slot. */
    (void)fake_image(s_image, FW_SLOT_B, 2U, FLASH_MAP_SLOT_SIZE - FLASH_MAP_HEADER_SIZE, 0U);
    CHECK(reason_of(FW_SLOT_B) == FW_REASON_NONE);
    CHECK(reason_of(FW_SLOT_NONE) == FW_REASON_HEADER);
    CHECK(fw_image_check(NULL, FW_SLOT_A).reason == FW_REASON_HEADER);
}

static void test_every_changed_byte_is_found(void)
{
    const uint32_t size = fake_image(s_image, FW_SLOT_A, 1U, 0x400U, 0U);

    for (uint32_t i = 0U; i < size; i++) {
        if ((i >= sizeof(fw_image_header_t)) && (i < FLASH_MAP_HEADER_SIZE)) {
            continue; /* Unused rest of the header. */
        }
        s_image[i] ^= 0x10U;
        CHECK(reason_of(FW_SLOT_A) != FW_REASON_NONE);
        s_image[i] ^= 0x10U;
    }
    CHECK(reason_of(FW_SLOT_A) == FW_REASON_NONE);
}

/* The CRC in BEGIN must tell two versions of the same program apart. */
static void test_file_crc_depends_on_the_version(void)
{
    static uint8_t other[0x600];
    const uint32_t size = fake_image(s_image, FW_SLOT_A, 1U, 0x400U, 0U);

    (void)memcpy(other, s_image, size);
    other[offsetof(fw_image_header_t, fw_version)] = 2U;
    fake_image_seal(other);
    CHECK(fw_image_check(s_image, FW_SLOT_A).reason == FW_REASON_NONE);
    CHECK(crc32_update(0U, s_image, size) != crc32_update(0U, other, size));
}

static void test_single_checks(void)
{
    const size_t vectors = FLASH_MAP_HEADER_SIZE;
    const uint32_t start = FLASH_MAP_SLOT_A_ADDRESS + FLASH_MAP_HEADER_SIZE;
    fw_image_report_t report;

    static const uint32_t bad_sizes[] = {0U, 0x1FCU, 0x201U, 0x1FE04U, 0xFFFFFFFCU};
    for (size_t i = 0U; i < 5U; i++) {
        (void)fake_image(s_image, FW_SLOT_A, 1U, 0x400U, 0U);
        set_field(offsetof(fw_image_header_t, payload_size), bad_sizes[i]);
        CHECK(reason_of(FW_SLOT_A) == FW_REASON_SIZE);
    }
    static const uint32_t bad_stacks[] = {0U, 0x20000000U, 0x20020008U, 0x2001FFFCU, 0x10000100U};
    for (size_t i = 0U; i < 5U; i++) {
        (void)fake_image(s_image, FW_SLOT_A, 1U, 0x400U, 0U);
        set_field(vectors, bad_stacks[i]);
        CHECK(reason_of(FW_SLOT_A) == FW_REASON_VECTOR);
    }
    /* No Thumb bit, boot manager, in the table itself, behind the image, other slot. */
    const uint32_t bad_entries[] = {start + 0x100U, 0x08000189U, start + 1U, start + 0x401U,
                                    FLASH_MAP_SLOT_B_ADDRESS + 0x389U};
    for (size_t i = 0U; i < 5U; i++) {
        (void)fake_image(s_image, FW_SLOT_A, 1U, 0x400U, 0U);
        set_field(vectors + 4U, bad_entries[i]);
        CHECK(reason_of(FW_SLOT_A) == FW_REASON_VECTOR);
    }
    (void)fake_image(s_image, FW_SLOT_A, 1U, 0x400U, 0U);
    s_image[offsetof(fw_image_header_t, signature)] = 'X';
    fake_image_seal(s_image);
    report = fw_image_check(s_image, FW_SLOT_A);
    CHECK(report.crc_ok && report.vector_ok && !report.signature_ok);
    CHECK(report.reason == FW_REASON_SIGNATURE);
    (void)memset(s_image, 0xFF, sizeof(s_image)); /* Erased slot. */
    CHECK(reason_of(FW_SLOT_A) == FW_REASON_HEADER);
}

int main(void)
{
    test_crc_matches_the_standard();
    test_good_images_are_accepted();
    test_every_changed_byte_is_found();
    test_file_crc_depends_on_the_version();
    test_single_checks();
    return check_report();
}
