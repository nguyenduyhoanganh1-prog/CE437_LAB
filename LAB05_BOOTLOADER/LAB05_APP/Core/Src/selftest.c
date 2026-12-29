/**
 * @file  selftest.c
 * @brief Decides whether this image is fit to be confirmed.
 */
#include "selftest.h"

#include <stddef.h>
#include <stdint.h>

#include "board.h"
#include "flash_port.h"
#include "fw_image.h"

#define EXPECTED_CLOCK_HZ (168000000UL)
#define RAM_TEST_WORDS    (64U)

static bool ram_is_good(void)
{
    static const uint32_t patterns[] = {0x55555555U, 0xAAAAAAAAU, 0x00000000U, 0xFFFFFFFFU};
    static volatile uint32_t buffer[RAM_TEST_WORDS];

    for (size_t p = 0U; p < (sizeof(patterns) / sizeof(patterns[0])); p++) {
        for (uint32_t i = 0U; i < RAM_TEST_WORDS; i++) {
            buffer[i] = patterns[p] ^ i; /* The index also finds address errors. */
        }
        for (uint32_t i = 0U; i < RAM_TEST_WORDS; i++) {
            if (buffer[i] != (patterns[p] ^ i)) {
                return false;
            }
        }
    }
    return true;
}

selftest_result_t selftest_run(fw_slot_t running)
{
    const uint8_t *image =
        flash_port_data((running == FW_SLOT_B) ? FLASH_AREA_SLOT_B : FLASH_AREA_SLOT_A);

    return (selftest_result_t){
        .image = (fw_image_check(image, running).reason == FW_REASON_NONE),
        .clock = (board_clock_hz() == EXPECTED_CLOCK_HZ),
        .ram = ram_is_good(),
        .demo = ((fw_image_header(image).flags & FW_IMAGE_FLAG_SELFTEST_FAIL) == 0U),
    };
}

bool selftest_passed(selftest_result_t result)
{
    return result.image && result.clock && result.ram && result.demo;
}
