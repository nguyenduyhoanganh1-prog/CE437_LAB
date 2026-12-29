/**
 * @file  app_main.c
 * @brief Demo application: heartbeat, self-test and reception of the next image.
 */
#include "app_main.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "app_timing.h"
#include "board.h"
#include "diag_log.h"
#include "flash_port.h"
#include "fw_image.h"
#include "selftest.h"
#include "uart_port.h"
#include "update_cli.h"
#include "update_manager.h"

#define HEARTBEAT_MS (1000U)
#define FAIL_RESET_MS (1000U) /* Time to read the log before the rollback. */

static periodic_t s_heartbeat;
static uint32_t s_counter;
static uint32_t s_version;
static bool s_rollback_wanted;
static uint32_t s_failed_ms;

static fw_image_header_t own_header(void)
{
    return fw_image_header(flash_port_data(
        (board_running_slot() == FW_SLOT_B) ? FLASH_AREA_SLOT_B : FLASH_AREA_SLOT_A));
}

static bool is_on_trial(void)
{
    return (update_status()->metadata.state == FW_STATE_PENDING) &&
           (update_status()->metadata.candidate == board_running_slot());
}

static void run_selftest(void)
{
    const selftest_result_t result = selftest_run(board_running_slot());
    const bool passed = selftest_passed(result);
    const char *action = "NONE";

    if (is_on_trial()) {
        action = passed ? "WAIT_CONFIRM" : "RESET_FOR_ROLLBACK";
        s_rollback_wanted = !passed;
        s_failed_ms = board_now_ms();
    }
    diag_log("APP", "selftest=%s image=%d clock=%d ram=%d demo=%d action=%s",
             passed ? "PASS" : "FAIL", (int)result.image, (int)result.clock, (int)result.ram,
             (int)result.demo, action);
    update_set_selftest(passed);
}

static bool extra_command(const char *command)
{
    if (strcmp(command, "SELFTEST") != 0) {
        return false;
    }
    run_selftest();
    return true;
}

/* A program that hangs: only the watchdog and the boot manager can help now. */
static void hang_if_requested(uint32_t flags)
{
    if ((flags & FW_IMAGE_FLAG_HANG) == 0U) {
        return;
    }
    diag_log("APP", "demo flag HANG: waiting for the watchdog");
    for (;;) {
        /* The log still leaves through the UART interrupt. */
    }
}

void app_main_init(void)
{
    const fw_image_header_t header = own_header();
    const uint32_t now_ms = board_now_ms();

    s_version = header.fw_version;
    s_counter = 0U;
    s_rollback_wanted = false;
    diag_log_set_time(now_ms);
    diag_log("APP", "start ver=%lu slot=%c size=%lu flags=0x%lX", (unsigned long)s_version,
             flash_map_slot_name(board_running_slot()), (unsigned long)header.payload_size,
             (unsigned long)header.flags);
    hang_if_requested(header.flags);

    update_init(board_running_slot());
    update_cli_init(extra_command);
    run_selftest();
    (void)periodic_init(&s_heartbeat, HEARTBEAT_MS, now_ms);
}

void app_main_process(void)
{
    const uint32_t now_ms = board_now_ms();

    diag_log_set_time(now_ms);
    board_watchdog_refresh();
    uart_port_poll();
    update_cli_poll(now_ms);
    update_poll(now_ms);
    board_show(board_running_slot(), is_on_trial());

    if (periodic_is_due(&s_heartbeat, now_ms)) {
        s_counter++;
        diag_log("APP", "ver=%lu slot=%c heartbeat=%lu state=%s", (unsigned long)s_version,
                 flash_map_slot_name(board_running_slot()), (unsigned long)s_counter,
                 fw_state_name(update_status()->metadata.state));
    }
    if (s_rollback_wanted && ((now_ms - s_failed_ms) >= FAIL_RESET_MS)) {
        s_rollback_wanted = false;
        board_reset();
    }
}
