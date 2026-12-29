/**
 * @file  update_manager.c
 * @brief Receives an image into the free slot and moves it through the states.
 */
#include "update_manager.h"

#include <stddef.h>
#include <string.h>

#include "app_error.h"
#include "board.h"
#include "crc32.h"
#include "diag_log.h"
#include "flash_port.h"

#define WORD_SIZE (4U)

static update_status_t s_status;
static uint32_t s_last_ms; /* Last accepted BEGIN or DATA. */

static flash_area_t slot_area(fw_slot_t slot)
{
    return (slot == FW_SLOT_B) ? FLASH_AREA_SLOT_B : FLASH_AREA_SLOT_A;
}

/* Never the running slot, never the active one. */
static fw_slot_t choose_target(fw_slot_t running, fw_slot_t active)
{
    const fw_slot_t keep = (running != FW_SLOT_NONE) ? running : active;

    if (keep == FW_SLOT_NONE) {
        return FW_SLOT_A;
    }
    return (flash_map_other_slot(keep) == active) ? FW_SLOT_NONE : flash_map_other_slot(keep);
}

/* Store the new metadata, then log. On an error the old state stays valid. */
static bool store(metadata_t next)
{
    const fw_state_t old = s_status.metadata.state;

    if (metadata_save(&next) != APP_OK) {
        diag_log("STATE", "%s -> %s result=ERROR reason=%s", fw_state_name(old),
                 fw_state_name(next.state), fw_reason_name(FW_REASON_FLASH));
        return false;
    }
    s_status.metadata = next;
    diag_log("STATE", "%s -> %s reason=%s ver=%lu seq=%lu", fw_state_name(old),
             fw_state_name(next.state), fw_reason_name(next.reason),
             (unsigned long)s_status.version, (unsigned long)s_status.next_sequence);
    return true;
}

static metadata_t with_state(fw_state_t state, fw_reason_t reason)
{
    metadata_t next = s_status.metadata;

    next.state = state;
    next.reason = reason;
    return next;
}

/* Back to the state before BEGIN. The candidate slot is not usable any more. */
static void end_session(fw_reason_t reason)
{
    metadata_t next = with_state(
        (s_status.metadata.active == FW_SLOT_NONE) ? FW_STATE_IDLE : FW_STATE_CONFIRMED, reason);

    next.candidate = FW_SLOT_NONE;
    (void)store(next); /* If this fails, the boot manager ends the session after a reset. */
    s_status.size = 0U;
    s_status.received = 0U;
    s_status.next_sequence = 0U;
}

void update_init(fw_slot_t running)
{
    s_status = (update_status_t){.running = running};
    (void)metadata_load(&s_status.metadata);
    s_status.target = choose_target(running, s_status.metadata.active);
    if (running != FW_SLOT_NONE) {
        s_status.version = fw_image_header(flash_port_data(slot_area(running))).fw_version;
    }
}

static fw_reason_t check_begin(uint32_t version, uint32_t size, bool force)
{
    const metadata_t *metadata = &s_status.metadata;

    if ((metadata->state == FW_STATE_RECEIVING) || (metadata->state == FW_STATE_VERIFIED) ||
        (metadata->state == FW_STATE_PENDING) || (s_status.target == FW_SLOT_NONE)) {
        return FW_REASON_STATE;
    }
    if ((size < FW_IMAGE_MIN_SIZE) || (size > FLASH_MAP_SLOT_SIZE) || ((size % WORD_SIZE) != 0U)) {
        return FW_REASON_SIZE;
    }
    if ((version == 0U) || (!force && (metadata->active != FW_SLOT_NONE) &&
                            (version < metadata->version[metadata->active]))) {
        return FW_REASON_DOWNGRADE;
    }
    return FW_REASON_NONE;
}

fw_reason_t update_begin(uint32_t version, uint32_t size, uint32_t crc, bool force,
                         uint32_t now_ms)
{
    const fw_reason_t reason = check_begin(version, size, force);
    metadata_t next;

    if (reason != FW_REASON_NONE) {
        return reason;
    }
    s_status.version = version;
    s_status.size = size;
    s_status.crc = crc;
    s_status.received = 0U;
    s_status.next_sequence = 0U;
    s_last_ms = now_ms;

    /* Stored before the erase: after a power failure nobody trusts this slot. */
    next = with_state(FW_STATE_RECEIVING, FW_REASON_NONE);
    next.candidate = s_status.target;
    next.version[s_status.target] = 0U;
    next.attempt = 0U;
    if (!store(next)) {
        return FW_REASON_FLASH;
    }
    board_watchdog_refresh();
    if (flash_port_erase(slot_area(s_status.target)) != APP_OK) {
        end_session(FW_REASON_FLASH);
        return FW_REASON_FLASH;
    }
    board_watchdog_refresh();
    s_last_ms = board_now_ms(); /* The erase itself took about 1 s. */
    return FW_REASON_NONE;
}

fw_reason_t update_data(uint32_t sequence, uint32_t offset, const uint8_t *data, uint32_t length,
                        uint32_t now_ms)
{
    if (s_status.metadata.state != FW_STATE_RECEIVING) {
        return FW_REASON_STATE;
    }
    if (sequence != s_status.next_sequence) {
        return FW_REASON_SEQUENCE;
    }
    if ((data == NULL) || (length == 0U) || (length > UPDATE_BLOCK_SIZE) ||
        ((length % WORD_SIZE) != 0U)) {
        return FW_REASON_LENGTH;
    }
    /* Written as a difference, so offset + length cannot overflow. */
    if ((offset != s_status.received) || (length > (s_status.size - s_status.received))) {
        return FW_REASON_OFFSET;
    }
    if (flash_port_write(slot_area(s_status.target), offset, data, length) != APP_OK) {
        end_session(FW_REASON_FLASH);
        return FW_REASON_FLASH;
    }
    s_status.received += length;
    s_status.next_sequence++;
    s_last_ms = now_ms;
    return FW_REASON_NONE;
}

static fw_reason_t check_image(fw_image_report_t *report)
{
    const uint8_t *image = flash_port_data(slot_area(s_status.target));

    if (crc32_update(0U, image, s_status.size) != s_status.crc) {
        report->reason = FW_REASON_CRC;
        return FW_REASON_CRC;
    }
    *report = fw_image_check(image, s_status.target);
    if (report->reason != FW_REASON_NONE) {
        return report->reason;
    }
    /* The header must repeat what BEGIN said, or the version check was worthless. */
    if ((fw_image_header(image).fw_version != s_status.version) ||
        ((fw_image_header(image).payload_size + FLASH_MAP_HEADER_SIZE) != s_status.size)) {
        report->header_ok = false;
        report->reason = FW_REASON_HEADER;
    }
    return report->reason;
}

fw_reason_t update_end(fw_image_report_t *report)
{
    fw_reason_t reason;

    *report = (fw_image_report_t){.reason = FW_REASON_STATE};
    if (s_status.metadata.state != FW_STATE_RECEIVING) {
        return FW_REASON_STATE;
    }
    if (s_status.received != s_status.size) {
        report->reason = FW_REASON_INCOMPLETE;
        return FW_REASON_INCOMPLETE;
    }
    reason = check_image(report);
    if (reason != FW_REASON_NONE) {
        end_session(reason);
        return reason;
    }
    if (!store(with_state(FW_STATE_VERIFIED, FW_REASON_NONE)) ||
        !store(with_state(FW_STATE_PENDING, FW_REASON_NONE))) {
        return FW_REASON_FLASH; /* The boot manager drops an image that is not PENDING. */
    }
    return FW_REASON_NONE;
}

/* The boot manager is trying exactly this program. */
static bool is_on_trial(void)
{
    return (s_status.metadata.state == FW_STATE_PENDING) &&
           (s_status.running != FW_SLOT_NONE) &&
           (s_status.metadata.candidate == s_status.running);
}

fw_reason_t update_abort(void)
{
    const fw_state_t state = s_status.metadata.state;

    if (is_on_trial() || ((state != FW_STATE_RECEIVING) && (state != FW_STATE_VERIFIED) &&
                          (state != FW_STATE_PENDING))) {
        return FW_REASON_STATE;
    }
    end_session(FW_REASON_ABORTED);
    return FW_REASON_NONE;
}

fw_reason_t update_confirm(const char *token)
{
    metadata_t next;

    if (!is_on_trial()) {
        return FW_REASON_STATE;
    }
    if (!s_status.selftest_passed) {
        return FW_REASON_SELFTEST_FAIL;
    }
    if ((token == NULL) || (strcmp(token, UPDATE_CONFIRM_TOKEN) != 0)) {
        return FW_REASON_TOKEN;
    }
    next = with_state(FW_STATE_CONFIRMED, FW_REASON_NONE);
    next.active = s_status.running;
    next.candidate = FW_SLOT_NONE;
    next.attempt = 0U;
    next.version[s_status.running] = s_status.version;
    if (!store(next)) {
        return FW_REASON_FLASH;
    }
    s_status.target = choose_target(s_status.running, next.active);
    return FW_REASON_NONE;
}

void update_set_selftest(bool passed)
{
    s_status.selftest_passed = passed;
    if (!passed && is_on_trial() && (s_status.metadata.reason != FW_REASON_SELFTEST_FAIL)) {
        (void)store(with_state(FW_STATE_PENDING, FW_REASON_SELFTEST_FAIL));
    }
}

void update_poll(uint32_t now_ms)
{
    /* Signed: update_begin() takes its time after the erase, so s_last_ms can be a
     * little later than now_ms, which the main loop has read before. */
    const int32_t idle_ms = (int32_t)(now_ms - s_last_ms);

    if ((s_status.metadata.state == FW_STATE_RECEIVING) &&
        (idle_ms >= (int32_t)UPDATE_TIMEOUT_MS)) {
        diag_log("UPD", "session closed reason=%s rx=%lu/%lu", fw_reason_name(FW_REASON_TIMEOUT),
                 (unsigned long)s_status.received, (unsigned long)s_status.size);
        end_session(FW_REASON_TIMEOUT);
    }
}

const update_status_t *update_status(void)
{
    return &s_status;
}
