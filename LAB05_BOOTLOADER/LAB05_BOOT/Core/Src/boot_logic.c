/**
 * @file  boot_logic.c
 * @brief Which image starts?
 */
#include "boot_logic.h"

#include <stddef.h>

/* Newest valid image. With metadata, only images that were confirmed once count:
 * a slot that was rolled back or half received has version 0 there. */
static fw_slot_t best_image(const boot_input_t *input)
{
    fw_slot_t best = FW_SLOT_NONE;

    for (uint32_t i = 0U; i < (uint32_t)FW_SLOT_COUNT; i++) {
        const bool trusted = !input->has_metadata || (input->metadata->version[i] != 0U);

        if (input->image_valid[i] && trusted &&
            ((best == FW_SLOT_NONE) || (input->image_version[i] > input->image_version[best]))) {
            best = (fw_slot_t)i;
        }
    }
    return best;
}

static bool is_valid(const boot_input_t *input, fw_slot_t slot)
{
    return (slot < FW_SLOT_COUNT) && input->image_valid[slot];
}

/* Start the active image, or the best other one if the active one is damaged. */
static boot_decision_t run_active(const boot_input_t *input, metadata_t next, fw_state_t state,
                                  fw_reason_t reason)
{
    next.candidate = FW_SLOT_NONE;
    next.attempt = 0U;
    next.state = state;
    next.reason = reason;

    if (!is_valid(input, next.active)) {
        if (next.active != FW_SLOT_NONE) {
            next.reason = FW_REASON_ACTIVE_INVALID;
            next.version[next.active] = 0U;
        }
        next.active = best_image(input);
        next.state = (next.active == FW_SLOT_NONE) ? FW_STATE_IDLE : FW_STATE_ROLLBACK;
    }
    return (boot_decision_t){.slot = next.active, .store = true, .metadata = next};
}

static boot_decision_t try_candidate(const boot_input_t *input)
{
    metadata_t next = *input->metadata;
    fw_reason_t reason = FW_REASON_NONE;
    boot_decision_t decision;

    if (!is_valid(input, next.candidate)) {
        reason = FW_REASON_CANDIDATE_INVALID;
    } else if (next.reason == FW_REASON_SELFTEST_FAIL) {
        reason = FW_REASON_SELFTEST_FAIL; /* Left by the application. */
    } else if (next.attempt >= BOOT_LOGIC_MAX_ATTEMPTS) {
        reason = FW_REASON_NOT_CONFIRMED;
    }
    if (reason == FW_REASON_NONE) {
        next.attempt++;
        return (boot_decision_t){.slot = next.candidate, .store = true, .metadata = next};
    }
    decision = run_active(input, next, FW_STATE_ROLLBACK, reason);
    if (decision.slot == FW_SLOT_NONE) {
        decision.metadata.reason = reason; /* More useful than "no active image". */
    }
    decision.rollback = true;
    return decision;
}

/* No usable record: rebuild it from the images themselves. */
static boot_decision_t rebuild(const boot_input_t *input)
{
    const fw_slot_t slot = best_image(input);
    metadata_t next = *input->metadata;

    if (slot == FW_SLOT_NONE) {
        /* Nothing is stored, so an image flashed by ST-Link is still found later. */
        return (boot_decision_t){.slot = FW_SLOT_NONE, .metadata = next};
    }
    next.state = FW_STATE_CONFIRMED;
    next.active = slot;
    next.version[slot] = input->image_version[slot];
    next.reason = input->is_blank ? FW_REASON_FIRST_BOOT : FW_REASON_META_RECOVERED;
    return (boot_decision_t){.slot = slot, .store = true, .metadata = next};
}

boot_decision_t boot_logic_decide(const boot_input_t *input)
{
    const metadata_t *metadata = input->metadata;

    if (!input->has_metadata) {
        return rebuild(input);
    }
    switch (metadata->state) {
    case FW_STATE_PENDING:
        return try_candidate(input);
    case FW_STATE_RECEIVING:
    case FW_STATE_VERIFIED: /* Reset between the two records of END. */
        return run_active(input, *metadata,
                          (metadata->active == FW_SLOT_NONE) ? FW_STATE_IDLE : FW_STATE_CONFIRMED,
                          FW_REASON_UPDATE_INTERRUPTED);
    default:
        break;
    }
    if (is_valid(input, metadata->active)) {
        return (boot_decision_t){.slot = metadata->active, .metadata = *metadata}; /* Normal. */
    }
    if ((metadata->active == FW_SLOT_NONE) && (best_image(input) == FW_SLOT_NONE)) {
        return (boot_decision_t){.slot = FW_SLOT_NONE, .metadata = *metadata};
    }
    return run_active(input, *metadata, metadata->state, metadata->reason);
}
