/** @file test_metadata.c  Host tests: journal, sector change, damage and power failure. */
#include "check.h"
#include "host_fakes.h"
#include "metadata.h"

#define RECORDS (FLASH_MAP_META_SIZE / 64U)

static metadata_t s_loaded;

static void test_blank_device(void)
{
    fake_flash_reset();
    CHECK(!metadata_load(&s_loaded));
    CHECK(metadata_is_blank());
    CHECK((s_loaded.state == FW_STATE_IDLE) && (s_loaded.active == FW_SLOT_NONE));
    CHECK(metadata_damage(false) != APP_OK);
    CHECK(!metadata_load(NULL) && (metadata_save(NULL) == APP_ERR_PARAM));
}

static void test_every_save_can_be_loaded(void)
{
    metadata_t next;

    fake_flash_reset();
    (void)metadata_load(&next);
    for (uint32_t i = 1U; i <= (3U * RECORDS); i++) {
        next.state = (fw_state_t)(i % FW_STATE_COUNT);
        next.active = (fw_slot_t)(i % 3U);
        next.version[FW_SLOT_B] = i;
        CHECK(metadata_save(&next) == APP_OK);
        CHECK(metadata_load(&s_loaded));
        CHECK((s_loaded.counter == i) && (s_loaded.version[FW_SLOT_B] == i));
        CHECK((s_loaded.state == next.state) && (s_loaded.active == next.active));
    }
    CHECK(!metadata_is_blank());
    /* 768 records need only 3 erases: that is why a journal is used. */
    CHECK((fake_flash_erases(FLASH_AREA_META0) + fake_flash_erases(FLASH_AREA_META1)) == 3U);
}

static void test_damaged_record_falls_back(void)
{
    metadata_t next;

    fake_flash_reset();
    (void)metadata_load(&next);
    CHECK((metadata_save(&next) == APP_OK) && (metadata_save(&next) == APP_OK));
    CHECK(metadata_damage(false) == APP_OK);
    CHECK(metadata_load(&s_loaded) && (s_loaded.counter == 1U));
    CHECK((metadata_save(&s_loaded) == APP_OK) && metadata_load(&next) && (next.counter == 2U));
    CHECK(metadata_damage(true) == APP_OK);
    CHECK(!metadata_load(&s_loaded) && !metadata_is_blank());
    CHECK((metadata_save(&s_loaded) == APP_OK) && metadata_load(&s_loaded));
}

/* Cut the power at every word of one save, for every fill level that matters. */
static void test_power_failure_keeps_a_complete_record(void)
{
    static const uint32_t levels[] = {1U, 2U, RECORDS - 1U, RECORDS, RECORDS + 1U, 2U * RECORDS};

    for (size_t l = 0U; l < (sizeof(levels) / sizeof(levels[0])); l++) {
        for (uint32_t cut = 0U; cut <= 18U; cut++) {
            metadata_t next;

            fake_flash_reset();
            (void)metadata_load(&next);
            for (uint32_t i = 0U; i < levels[l]; i++) {
                next.version[FW_SLOT_A] = i + 1U;
                (void)metadata_save(&next);
            }
            next.version[FW_SLOT_A] = levels[l] + 1U;
            fake_flash_cut_after(cut);
            (void)metadata_save(&next);
            fake_flash_cut_after(FAKE_NO_CUT);

            CHECK(metadata_load(&s_loaded));
            CHECK((s_loaded.version[FW_SLOT_A] == levels[l]) ||
                  (s_loaded.version[FW_SLOT_A] == (levels[l] + 1U)));
            CHECK(s_loaded.counter == s_loaded.version[FW_SLOT_A]);
            CHECK(metadata_save(&s_loaded) == APP_OK); /* The journal still works. */
            CHECK(metadata_load(&next) && (next.counter == s_loaded.counter));
        }
    }
}

int main(void)
{
    test_blank_device();
    test_every_save_can_be_loaded();
    test_damaged_record_falls_back();
    test_power_failure_keeps_a_complete_record();
    return check_report();
}
