/** @file test_boot_logic.c  Host tests: which image starts in which situation. */
#include "boot_logic.h"
#include "check.h"

#define A FW_SLOT_A
#define B FW_SLOT_B
#define NONE FW_SLOT_NONE

static metadata_t meta(fw_state_t state, fw_slot_t active, fw_slot_t candidate, uint32_t attempt,
                       fw_reason_t reason, uint32_t version_a, uint32_t version_b)
{
    return (metadata_t){.state = state, .active = active, .candidate = candidate,
                        .attempt = attempt, .reason = reason, .version = {version_a, version_b}};
}

/* Image versions; 0 = invalid image. */
static boot_decision_t decide(const metadata_t *metadata, uint32_t image_a, uint32_t image_b)
{
    const boot_input_t input = {
        .metadata = metadata, .has_metadata = true,
        .image_valid = {image_a != 0U, image_b != 0U}, .image_version = {image_a, image_b},
    };
    return boot_logic_decide(&input);
}

static void test_normal_start_writes_nothing(void)
{
    const metadata_t confirmed = meta(FW_STATE_CONFIRMED, A, NONE, 0U, FW_REASON_NONE, 1U, 0U);
    const metadata_t rolled = meta(FW_STATE_ROLLBACK, A, NONE, 0U, FW_REASON_SELFTEST_FAIL, 1U, 0U);
    boot_decision_t d = decide(&confirmed, 1U, 5U);

    CHECK((d.slot == A) && !d.store && !d.rollback);
    d = decide(&rolled, 1U, 2U); /* The bad image in B is still valid by CRC. */
    CHECK((d.slot == A) && !d.store && (d.metadata.reason == FW_REASON_SELFTEST_FAIL));
}

static void test_candidate_is_tried_three_times(void)
{
    metadata_t m = meta(FW_STATE_PENDING, A, B, 0U, FW_REASON_NONE, 1U, 0U);

    for (uint32_t i = 1U; i <= BOOT_LOGIC_MAX_ATTEMPTS; i++) {
        const boot_decision_t d = decide(&m, 1U, 2U);

        CHECK((d.slot == B) && d.store && !d.rollback && (d.metadata.attempt == i));
        m = d.metadata;
    }
    const boot_decision_t d = decide(&m, 1U, 2U);
    CHECK((d.slot == A) && d.rollback && (d.metadata.state == FW_STATE_ROLLBACK));
    CHECK((d.metadata.reason == FW_REASON_NOT_CONFIRMED) && (d.metadata.candidate == NONE));
}

static void test_bad_candidates_are_rolled_back(void)
{
    metadata_t m = meta(FW_STATE_PENDING, A, B, 1U, FW_REASON_SELFTEST_FAIL, 1U, 0U);
    boot_decision_t d = decide(&m, 1U, 2U);

    CHECK((d.slot == A) && d.rollback && (d.metadata.reason == FW_REASON_SELFTEST_FAIL));
    m.reason = FW_REASON_NONE;
    d = decide(&m, 1U, 0U);
    CHECK((d.slot == A) && d.rollback && (d.metadata.reason == FW_REASON_CANDIDATE_INVALID));
    /* First installation failed: nothing to go back to, and the bad image must not be used. */
    m = meta(FW_STATE_PENDING, NONE, A, 1U, FW_REASON_SELFTEST_FAIL, 0U, 0U);
    d = decide(&m, 2U, 0U);
    CHECK((d.slot == NONE) && d.rollback && (d.metadata.state == FW_STATE_IDLE));
    CHECK(d.metadata.reason == FW_REASON_SELFTEST_FAIL);
    m = d.metadata;
    CHECK(decide(&m, 2U, 0U).slot == NONE); /* And also after the next reset. */
}

static void test_interrupted_update_keeps_the_active_image(void)
{
    static const fw_state_t states[] = {FW_STATE_RECEIVING, FW_STATE_VERIFIED};

    for (uint32_t i = 0U; i < 2U; i++) {
        metadata_t m = meta(states[i], A, B, 0U, FW_REASON_NONE, 1U, 0U);
        boot_decision_t d = decide(&m, 1U, 2U);

        CHECK((d.slot == A) && d.store && (d.metadata.state == FW_STATE_CONFIRMED));
        CHECK((d.metadata.reason == FW_REASON_UPDATE_INTERRUPTED) && (d.metadata.candidate == NONE));
        m = meta(states[i], NONE, A, 0U, FW_REASON_NONE, 0U, 0U);
        d = decide(&m, 0U, 0U);
        CHECK((d.slot == NONE) && (d.metadata.state == FW_STATE_IDLE));
    }
}

static void test_damaged_active_image(void)
{
    metadata_t m = meta(FW_STATE_CONFIRMED, B, NONE, 0U, FW_REASON_NONE, 1U, 2U);
    boot_decision_t d = decide(&m, 1U, 0U);

    CHECK((d.slot == A) && d.store && (d.metadata.reason == FW_REASON_ACTIVE_INVALID));
    CHECK((d.metadata.active == A) && (d.metadata.version[B] == 0U));
    m.version[A] = 0U; /* A was never confirmed: do not use it. */
    CHECK(decide(&m, 1U, 0U).slot == NONE);
    m.version[A] = 1U;
    CHECK(decide(&m, 0U, 0U).slot == NONE);
}

static void test_without_metadata_the_newest_image_starts(void)
{
    metadata_t m = meta(FW_STATE_IDLE, NONE, NONE, 0U, FW_REASON_NONE, 0U, 0U);
    boot_input_t input = {.metadata = &m, .is_blank = true};
    boot_decision_t d = boot_logic_decide(&input);

    CHECK((d.slot == NONE) && !d.store);
    input.image_valid[A] = true;
    input.image_version[A] = 1U;
    d = boot_logic_decide(&input);
    CHECK((d.slot == A) && d.store && (d.metadata.reason == FW_REASON_FIRST_BOOT));
    CHECK((d.metadata.state == FW_STATE_CONFIRMED) && (d.metadata.version[A] == 1U));
    input.image_valid[B] = true;
    input.image_version[B] = 3U;
    input.is_blank = false;
    d = boot_logic_decide(&input);
    CHECK((d.slot == B) && (d.metadata.reason == FW_REASON_META_RECOVERED));
}

int main(void)
{
    test_normal_start_writes_nothing();
    test_candidate_is_tried_three_times();
    test_bad_candidates_are_rolled_back();
    test_interrupted_update_keeps_the_active_image();
    test_damaged_active_image();
    test_without_metadata_the_newest_image_starts();
    return check_report();
}
