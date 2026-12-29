/**
 * @file  boot_app.c
 * @brief The boot manager.
 */
#include "boot_app.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "app_error.h"
#include "app_timing.h"
#include "board.h"
#include "boot_logic.h"
#include "diag_log.h"
#include "flash_port.h"
#include "fw_image.h"
#include "metadata.h"
#include "uart_port.h"
#include "update_cli.h"
#include "update_manager.h"

#define BOOT_VERSION     (0x0100UL) /* v1.0 */
#define REMINDER_MS      (5000U)

static periodic_t s_reminder;

static const uint8_t *slot_image(fw_slot_t slot)
{
    return flash_port_data((slot == FW_SLOT_B) ? FLASH_AREA_SLOT_B : FLASH_AREA_SLOT_A);
}

static bool slot_is_empty(const uint8_t *image)
{
    return (fw_image_header(image).magic == 0xFFFFFFFFU);
}

/* Check both images and tell the result. */
static void inspect_slots(boot_input_t *input)
{
    for (uint32_t i = 0U; i < (uint32_t)FW_SLOT_COUNT; i++) {
        const fw_slot_t slot = (fw_slot_t)i;
        const uint8_t *image = slot_image(slot);
        const fw_image_report_t report = fw_image_check(image, slot);

        input->image_valid[i] = (report.reason == FW_REASON_NONE);
        input->image_version[i] = input->image_valid[i] ? fw_image_header(image).fw_version : 0U;
        if (input->image_valid[i]) {
            uint32_t vectors[2];

            (void)memcpy(vectors, &image[FLASH_MAP_HEADER_SIZE], sizeof(vectors));
            diag_log("BOOT", "slot=%c addr=0x%08lX image=OK ver=%lu size=%lu sp=0x%08lX pc=0x%08lX",
                     flash_map_slot_name(slot), (unsigned long)flash_map_slot_address(slot),
                     (unsigned long)input->image_version[i],
                     (unsigned long)fw_image_header(image).payload_size,
                     (unsigned long)vectors[0], (unsigned long)vectors[1]);
        } else {
            diag_log("BOOT", "slot=%c addr=0x%08lX image=%s reason=%s", flash_map_slot_name(slot),
                     (unsigned long)flash_map_slot_address(slot),
                     slot_is_empty(image) ? "EMPTY" : "INVALID", fw_reason_name(report.reason));
        }
    }
}

/* Returns the slot to start after the new state has been stored. */
static fw_slot_t apply(const boot_input_t *input, boot_decision_t decision)
{
    metadata_t next = decision.metadata;

    if (decision.slot != FW_SLOT_NONE) {
        decision.store = decision.store || (next.boot_version != BOOT_VERSION);
    }
    next.boot_version = BOOT_VERSION;
    if (decision.store && (metadata_save(&next) != APP_OK)) {
        diag_log("BOOT", "ERROR metadata not stored");
        /* Without a stored attempt counter a bad candidate would be tried for ever. */
        if (next.state == FW_STATE_PENDING) {
            return ((next.active < FW_SLOT_COUNT) && input->image_valid[next.active])
                       ? next.active : FW_SLOT_NONE;
        }
    }
    if (decision.rollback) {
        diag_log("BOOT", "rollback reason=%s active=%c", fw_reason_name(next.reason),
                 flash_map_slot_name(next.active));
    } else if (next.state == FW_STATE_PENDING) {
        diag_log("BOOT", "candidate=%c state=PENDING attempt=%lu/%u",
                 flash_map_slot_name(next.candidate), (unsigned long)next.attempt,
                 BOOT_LOGIC_MAX_ATTEMPTS);
    } else if (next.state != input->metadata->state) {
        diag_log("BOOT", "state %s -> %s reason=%s", fw_state_name(input->metadata->state),
                 fw_state_name(next.state), fw_reason_name(next.reason));
    }
    return decision.slot;
}

static void enter_recovery(const char *cause)
{
    update_init(FW_SLOT_NONE);
    update_cli_init(NULL);
    board_show(FW_SLOT_NONE, true);
    (void)periodic_init(&s_reminder, REMINDER_MS, board_now_ms());
    diag_log("BOOT", "recovery mode cause=%s target=%c, type HELP", cause,
             flash_map_slot_name(update_status()->target));
}

void boot_app_init(void)
{
    metadata_t metadata;
    boot_input_t input = {.metadata = &metadata};
    fw_slot_t slot;

    diag_log_set_time(board_now_ms());
    input.has_metadata = metadata_load(&metadata);
    input.is_blank = metadata_is_blank();
    diag_log("BOOT", "reset=%s boot=v%lu.%lu active=%c state=%s record=%lu%s",
             board_take_reset_cause(), BOOT_VERSION >> 8U, BOOT_VERSION & 0xFFU,
             flash_map_slot_name(metadata.active), fw_state_name(metadata.state),
             (unsigned long)metadata.counter,
             input.has_metadata ? "" : (input.is_blank ? " metadata=BLANK" : " metadata=DAMAGED"));
    inspect_slots(&input);

    if (board_recovery_key_pressed()) {
        enter_recovery("KEY");
        return;
    }
    slot = apply(&input, boot_logic_decide(&input));
    if (slot >= FW_SLOT_COUNT) {
        enter_recovery("NO_IMAGE");
        return;
    }
    diag_log_set_time(board_now_ms());
    diag_log("BOOT", "start slot=%c ver=%lu vectors=0x%08lX", flash_map_slot_name(slot),
             (unsigned long)input.image_version[slot],
             (unsigned long)(flash_map_slot_address(slot) + FLASH_MAP_HEADER_SIZE));
    board_watchdog_start(); /* An image that hangs is reset and counted. */
    board_start_image(flash_map_slot_address(slot) + FLASH_MAP_HEADER_SIZE);
}

void boot_app_process(void)
{
    const uint32_t now_ms = board_now_ms();

    diag_log_set_time(now_ms);
    board_watchdog_refresh();
    uart_port_poll();
    update_cli_poll(now_ms);
    update_poll(now_ms);
    if (periodic_is_due(&s_reminder, now_ms) &&
        (update_status()->metadata.state != FW_STATE_RECEIVING)) {
        diag_log("BOOT", "recovery mode waiting state=%s",
                 fw_state_name(update_status()->metadata.state));
    }
}
