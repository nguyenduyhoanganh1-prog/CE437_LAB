/**
 * @file  test_lab5.c
 * @brief Host tests: boot manager and application together, tests T1 to T8 of the
 *        lab sheet, and a power failure at every single Flash operation.
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "app_main.h"
#include "boot_app.h"
#include "check.h"
#include "crc32.h"
#include "fw_image.h"
#include "host_fakes.h"
#include "metadata.h"
#include "update_cli.h"
#include "update_manager.h"

#define SMALL (0x400U)

static uint8_t s_file[FLASH_MAP_SLOT_SIZE];
static uint32_t s_size;

/* ---------- Helpers ---------- */

/* One reset: boot manager, then the application if one was started. */
static void reset_device(const char *cause)
{
    g_fake_reset_cause = cause;
    g_fake_reset = false;
    g_fake_started = 0U;
    g_fake_running = FW_SLOT_NONE;
    g_fake_now_ms = 0U;
    boot_app_init();
    if (g_fake_started == 0U) {
        return;
    }
    g_fake_running = (g_fake_started == (FLASH_MAP_SLOT_A_ADDRESS + FLASH_MAP_HEADER_SIZE))
                         ? FW_SLOT_A : FW_SLOT_B;
    if ((fw_image_header(flash_port_data((g_fake_running == FW_SLOT_A) ? FLASH_AREA_SLOT_A
                                                                      : FLASH_AREA_SLOT_B)).flags &
         FW_IMAGE_FLAG_HANG) == 0U) {
        app_main_init(); /* An image that hangs would never come back from here. */
    }
}

static void run_for(uint32_t ms)
{
    for (uint32_t i = 0U; (i < ms) && !g_fake_reset; i += 10U) {
        g_fake_now_ms += 10U;
        if (g_fake_running == FW_SLOT_NONE) {
            boot_app_process();
        } else {
            app_main_process();
        }
    }
}

static void command(const char *text)
{
    for (; *text != '\0'; text++) {
        update_cli_feed(*text, g_fake_now_ms);
    }
    update_cli_feed('\r', g_fake_now_ms);
}

static void send_begin(uint32_t version, const char *extra)
{
    char line[80];

    (void)snprintf(line, sizeof(line), "BEGIN %lu %lu %08lX%s", (unsigned long)version,
                   (unsigned long)s_size, (unsigned long)crc32_update(0U, s_file, s_size), extra);
    command(line);
}

static void send_block(uint32_t sequence, uint32_t offset, uint32_t length)
{
    char line[UPDATE_CLI_LINE_SIZE];
    int used = snprintf(line, sizeof(line), "DATA %lu %lu ", (unsigned long)sequence,
                        (unsigned long)offset);

    for (uint32_t i = 0U; i < length; i++) {
        used += snprintf(&line[used], sizeof(line) - (size_t)used, "%02X", s_file[offset + i]);
    }
    command(line);
}

static void send_blocks(uint32_t bytes)
{
    for (uint32_t offset = 0U; offset < bytes; offset += UPDATE_BLOCK_SIZE) {
        send_block(offset / UPDATE_BLOCK_SIZE, offset, UPDATE_BLOCK_SIZE);
    }
}

static void send_update(uint32_t version, uint32_t flags)
{
    s_size = fake_image(s_file, update_status()->target, version, SMALL, flags);
    send_begin(version, "");
    send_blocks(s_size);
    command("END");
}

/* A device with version 1 confirmed in slot A, as after "First start". */
static void new_device(void)
{
    fake_flash_reset();
    g_fake_key = false;
    (void)fake_image(fake_flash_data(FLASH_AREA_SLOT_A), FW_SLOT_A, 1U, SMALL, 0U);
    reset_device("POR");
    fake_log_clear();
}

static fw_state_t state(void) { return update_status()->metadata.state; }

static bool active_untouched(void)
{
    return fw_image_check(flash_port_data(FLASH_AREA_SLOT_A), FW_SLOT_A).reason == FW_REASON_NONE;
}

/* ---------- T1 to T8 ---------- */

static void test_t1_normal_start(void)
{
    fake_flash_reset();
    (void)fake_image(fake_flash_data(FLASH_AREA_SLOT_A), FW_SLOT_A, 1U, SMALL, 0U);
    fake_log_clear();
    reset_device("POR");
    CHECK(fake_log_has("[BOOT] reset=POR boot=v1.0 active=- state=IDLE record=0 metadata=BLANK"));
    CHECK(fake_log_has("slot=A addr=0x08020000 image=OK ver=1 size=1024 sp=0x20020000"));
    CHECK(fake_log_has("slot=B addr=0x08040000 image=EMPTY"));
    CHECK(fake_log_has("state IDLE -> CONFIRMED reason=FIRST_BOOT"));
    CHECK(fake_log_has("start slot=A ver=1 vectors=0x08020200"));
    CHECK(fake_log_has("[APP] start ver=1 slot=A") && g_fake_watchdog);
    CHECK(fake_log_has("selftest=PASS image=1 clock=1 ram=1 demo=1 action=NONE"));

    fake_log_clear();
    fake_flash_cut_after(FAKE_NO_CUT);
    reset_device("PIN");
    CHECK(fake_log_has("reset=PIN boot=v1.0 active=A state=CONFIRMED record=1"));
    CHECK(fake_flash_operations() == 0U); /* A normal start does not wear the Flash. */
    run_for(3000U);
    CHECK(fake_log_has("ver=1 slot=A heartbeat=3 state=CONFIRMED"));
}

static void test_t2_valid_update(void)
{
    new_device();
    CHECK(update_status()->target == FW_SLOT_B);
    send_update(2U, 0U);
    CHECK(fake_log_has("[STATE] CONFIRMED -> RECEIVING reason=NONE ver=2 seq=0"));
    CHECK(fake_log_has("target=B result=ACCEPT"));
    CHECK(fake_log_has("DATA seq=12 offset=768 len=64 result=ACK next=13"));
    CHECK(fake_log_has("header=OK size=OK crc=OK vector=OK signature=STUB_ACCEPT"));
    CHECK(fake_log_has("[STATE] RECEIVING -> VERIFIED reason=NONE ver=2 seq=24"));
    CHECK(fake_log_has("[STATE] VERIFIED -> PENDING"));
    CHECK(fake_log_has("END rx=1536/1536 result=ACCEPT"));
    CHECK(!g_fake_reset);
    command("RESET");
    CHECK(g_fake_reset);

    fake_log_clear();
    reset_device("SOFT");
    CHECK(fake_log_has("candidate=B state=PENDING attempt=1/3"));
    CHECK(fake_log_has("[APP] start ver=2 slot=B"));
    CHECK(fake_log_has("selftest=PASS") && fake_log_has("action=WAIT_CONFIRM"));
    command("CONFIRM wrong");
    CHECK(fake_log_has("CONFIRM result=NACK reason=TOKEN") && (state() == FW_STATE_PENDING));
    command("BEGIN 3 1024 0"); /* The only free slot holds the way back. */
    CHECK(fake_log_has("result=REJECT reason=WRONG_STATE"));
    command("ABORT");
    CHECK(fake_log_has("ABORT result=NACK reason=WRONG_STATE"));
    command("CONFIRM LAB5");
    CHECK(fake_log_has("[STATE] PENDING -> CONFIRMED reason=NONE ver=2"));
    CHECK((state() == FW_STATE_CONFIRMED) && (update_status()->metadata.active == FW_SLOT_B));
    CHECK(update_status()->target == FW_SLOT_A);

    reset_device("PIN");
    CHECK((g_fake_running == FW_SLOT_B) && active_untouched());
    send_update(3U, 0U); /* And back into slot A. */
    reset_device("SOFT");
    command("CONFIRM LAB5");
    reset_device("PIN");
    CHECK((g_fake_running == FW_SLOT_A) && (update_status()->metadata.version[FW_SLOT_A] == 3U));
}

static void test_t3_bad_crc_and_missing_data(void)
{
    new_device();
    s_size = fake_image(s_file, FW_SLOT_B, 2U, SMALL, 0U);
    send_begin(2U, "");
    s_file[700] ^= 1U; /* Changed on the way. */
    send_blocks(s_size);
    command("END");
    CHECK(fake_log_has("END rx=1536/1536 result=REJECT reason=CRC"));
    CHECK((state() == FW_STATE_CONFIRMED) && active_untouched());
    CHECK(!fake_log_has("VERIFIED"));

    fake_log_clear();
    s_size = fake_image(s_file, FW_SLOT_B, 2U, SMALL, 0U);
    send_begin(2U, "");
    send_blocks(s_size - UPDATE_BLOCK_SIZE);
    command("END");
    CHECK(fake_log_has("END rx=1472/1536 result=REJECT reason=INCOMPLETE"));
    CHECK(state() == FW_STATE_RECEIVING);
    send_block(23U, 1472U, UPDATE_BLOCK_SIZE); /* The missing block may still follow. */
    command("END");
    CHECK(state() == FW_STATE_PENDING);
    command("ABORT");
    CHECK((state() == FW_STATE_CONFIRMED) && (update_status()->metadata.active == FW_SLOT_A));

    /* Transfer correct, but the image was already damaged before it was sent. */
    s_size = fake_image(s_file, FW_SLOT_B, 2U, SMALL, 0U);
    s_file[700] ^= 1U;
    fake_log_clear();
    send_begin(2U, "");
    send_blocks(s_size);
    command("END");
    CHECK(fake_log_has("header=OK size=OK crc=- vector=-") && fake_log_has("reason=CRC"));
    reset_device("PIN");
    CHECK(g_fake_running == FW_SLOT_A);
}

static void test_t4_sequence_and_bounds(void)
{
    char line[64];

    new_device();
    s_size = fake_image(s_file, FW_SLOT_B, 2U, SMALL, 0U);
    send_block(0U, 0U, 64U);
    CHECK(fake_log_has("result=NACK reason=WRONG_STATE"));
    send_begin(2U, "");
    send_block(0U, 0U, 64U);
    fake_log_clear();
    send_block(0U, 0U, 64U); /* Repeated. */
    CHECK(fake_log_has("DATA seq=0 offset=0 len=64 result=NACK reason=SEQUENCE expected_seq=1"));
    send_block(5U, 320U, 64U); /* Skipped. */
    CHECK(fake_log_has("seq=5 offset=320 len=64 result=NACK reason=SEQUENCE expected_seq=1"));
    command("DATA 1 131072 00112233");
    command("DATA 1 4294967292 00112233"); /* offset + length overflows. */
    command("DATA 1 128 00112233");
    CHECK(fake_log_has("offset=4294967292 len=4 result=NACK reason=OFFSET"));
    CHECK((update_status()->received == 64U) && (update_status()->next_sequence == 1U));

    fake_log_clear();
    command("DATA 1 64 001122"); /* Not a whole word. */
    CHECK(fake_log_has("reason=LENGTH"));
    static const char *const bad[] = {"DATA 1 64 0011223", "DATA 1 64 0011223G", "DATA 1 64",
                                      "DATA -1 64 00112233", "DATA 1 99999999999 00112233",
                                      "DATA 1 64 00112233 1", "BEGIN 1 2", "BEGIN 2 1024 0 force",
                                      "BEGIN 2 1024 123456789", "FAULT", "FAULT META NOW"};
    for (size_t i = 0U; i < (sizeof(bad) / sizeof(bad[0])); i++) {
        fake_log_clear();
        command(bad[i]);
        CHECK(fake_log_has("result=NACK reason=SYNTAX"));
    }
    fake_log_clear();
    for (uint32_t i = 0U; i < 500U; i++) {
        update_cli_feed('A', 0U);
    }
    command("");
    CHECK(fake_log_has("reason=LINE_TOO_LONG"));
    command("  \t ");
    command("status");
    CHECK(fake_log_has("UNKNOWN_COMMAND"));
    CHECK((update_status()->received == 64U) && (state() == FW_STATE_RECEIVING));
    CHECK(active_untouched());

    /* Sizes that cannot fit are refused before anything is erased. */
    command("ABORT");
    static const uint32_t sizes[] = {0U, 1020U, 1026U, 131076U, 4294967292U};
    const uint32_t erases = fake_flash_erases(FLASH_AREA_SLOT_B);
    for (size_t i = 0U; i < (sizeof(sizes) / sizeof(sizes[0])); i++) {
        fake_log_clear();
        (void)snprintf(line, sizeof(line), "BEGIN 2 %lu 0x0", (unsigned long)sizes[i]);
        command(line);
        CHECK(fake_log_has("result=REJECT reason=SIZE"));
    }
    CHECK((fake_flash_erases(FLASH_AREA_SLOT_B) == erases) && (state() == FW_STATE_CONFIRMED));
    CHECK(fake_flash_erases(FLASH_AREA_SLOT_A) == 0U);
}

static void test_t5_signature_reject(void)
{
    new_device();
    s_size = fake_image(s_file, FW_SLOT_B, 2U, SMALL, 0U);
    s_file[offsetof(fw_image_header_t, signature)] = 'X';
    fake_image_seal(s_file);
    send_begin(2U, "");
    send_blocks(s_size);
    command("END");
    CHECK(fake_log_has("crc=OK vector=OK signature=STUB_REJECT"));
    CHECK(fake_log_has("END rx=1536/1536 result=REJECT reason=SIGNATURE"));
    CHECK(!fake_log_has("-> VERIFIED") && (state() == FW_STATE_CONFIRMED));
    CHECK(update_status()->metadata.reason == FW_REASON_SIGNATURE);
}

static void test_t6_rollback(void)
{
    new_device();
    send_update(2U, FW_IMAGE_FLAG_SELFTEST_FAIL);
    CHECK(state() == FW_STATE_PENDING);
    fake_log_clear();
    reset_device("SOFT");
    CHECK(fake_log_has("PENDING -> PENDING reason=SELFTEST_FAIL ver=2"));
    CHECK(fake_log_has("selftest=FAIL image=1 clock=1 ram=1 demo=0 action=RESET_FOR_ROLLBACK"));
    command("CONFIRM LAB5");
    CHECK(fake_log_has("CONFIRM result=NACK reason=SELFTEST_FAIL"));
    run_for(2000U);
    CHECK(g_fake_reset);
    reset_device("SOFT");
    CHECK(fake_log_has("[BOOT] rollback reason=SELFTEST_FAIL active=A"));
    CHECK((g_fake_running == FW_SLOT_A) && (state() == FW_STATE_ROLLBACK));
    reset_device("PIN");
    CHECK((g_fake_running == FW_SLOT_A) && (state() == FW_STATE_ROLLBACK));

    /* Reset in the middle of the reception. */
    s_size = fake_image(s_file, FW_SLOT_B, 3U, SMALL, 0U);
    send_begin(3U, "");
    send_blocks(512U);
    fake_log_clear();
    reset_device("PIN");
    CHECK(fake_log_has("state RECEIVING -> CONFIRMED reason=UPDATE_INTERRUPTED"));
    CHECK(g_fake_running == FW_SLOT_A);

    /* An image that hangs: the watchdog resets three times, then back to A. */
    send_update(4U, FW_IMAGE_FLAG_HANG);
    fake_log_clear();
    reset_device("SOFT");
    reset_device("IWDG");
    CHECK(g_fake_running == FW_SLOT_B);
    reset_device("IWDG");
    CHECK(fake_log_has("reset=IWDG") && fake_log_has("attempt=3/3"));
    reset_device("IWDG");
    CHECK(fake_log_has("rollback reason=NOT_CONFIRMED active=A") && (g_fake_running == FW_SLOT_A));

    /* Silence during the reception. */
    s_size = fake_image(s_file, FW_SLOT_B, 5U, SMALL, 0U);
    send_begin(5U, "");
    fake_log_clear();
    run_for(UPDATE_TIMEOUT_MS + 100U);
    CHECK(fake_log_has("session closed reason=TIMEOUT") && (state() == FW_STATE_CONFIRMED));
}

static void test_t7_downgrade(void)
{
    new_device();
    send_update(5U, 0U);
    reset_device("SOFT");
    command("CONFIRM LAB5");
    fake_log_clear();
    send_update(4U, 0U);
    CHECK(fake_log_has("BEGIN ver=4 size=1536") && fake_log_has("result=REJECT reason=DOWNGRADE"));
    CHECK(state() == FW_STATE_CONFIRMED);
    /* BEGIN lies about the version: found in the header. */
    s_size = fake_image(s_file, FW_SLOT_A, 4U, SMALL, 0U);
    send_begin(6U, "");
    send_blocks(s_size);
    fake_log_clear();
    command("END");
    CHECK(fake_log_has("result=REJECT reason=HEADER") && (state() == FW_STATE_CONFIRMED));
    /* With the lab flag it is allowed. */
    send_begin(4U, " FORCE");
    send_blocks(s_size);
    command("END");
    CHECK(state() == FW_STATE_PENDING);
    reset_device("SOFT");
    CHECK(g_fake_running == FW_SLOT_A);
}

static void check_status_line(const char *expected)
{
    fake_log_clear();
    command("STATUS");
    CHECK(fake_log_has(expected));
}

/* Found on the kit: the erase ends later than the time the main loop has read, and
 * the session was closed at once with reason=TIMEOUT. */
static void check_begin_survives_erase(void)
{
    fake_log_clear();
    fake_uart_type("BEGIN 2 1024 0\r");
    run_for(10U);
    CHECK(fake_log_has("target=B result=ACCEPT") && (state() == FW_STATE_RECEIVING));
    CHECK(!fake_log_has("reason=TIMEOUT"));
    run_for(UPDATE_TIMEOUT_MS + 100U);
    CHECK(fake_log_has("session closed reason=TIMEOUT"));
}

static void test_begin_is_not_a_timeout(void)
{
    new_device();
    check_begin_survives_erase(); /* Application. */

    fake_flash_reset();
    reset_device("POR");
    CHECK(g_fake_running == FW_SLOT_NONE);
    fake_log_clear();
    fake_uart_type("BEGIN 2 1024 0\r");
    run_for(10U);
    CHECK((state() == FW_STATE_RECEIVING) && !fake_log_has("reason=TIMEOUT")); /* Boot manager. */
}

static void test_t8_status_in_every_state(void)
{
    new_device();
    check_status_line("state=CONFIRMED active=A candidate=- attempt=0 reason=FIRST_BOOT rx=0/0");
    s_size = fake_image(s_file, FW_SLOT_B, 2U, SMALL, 0U);
    send_begin(2U, "");
    send_blocks(128U);
    check_status_line("state=RECEIVING active=A candidate=B attempt=0 reason=NONE rx=128/1536 next=2");
    command("ABORT");
    check_status_line("state=CONFIRMED active=A candidate=- attempt=0 reason=ABORTED rx=0/0 next=0");
    send_update(2U, 0U);
    check_status_line("state=PENDING active=A candidate=B attempt=0");
    reset_device("SOFT");
    check_status_line("state=PENDING active=A candidate=B attempt=1");
    command("CONFIRM LAB5");
    check_status_line("state=CONFIRMED active=B candidate=-");
    fake_log_clear();
    command("INFO");
    CHECK(fake_log_has("boot=v1.0 running=B active=B target=A verA=1 verB=2 state=CONFIRMED"));
    send_update(3U, FW_IMAGE_FLAG_SELFTEST_FAIL);
    reset_device("SOFT");
    reset_device("SOFT");
    check_status_line("state=ROLLBACK active=B candidate=- attempt=0 reason=SELFTEST_FAIL");
    fake_log_clear();
    command("HELP");
    command("SELFTEST");
    CHECK(fake_log_has("[HELP]") && fake_log_has("selftest=PASS"));
}

/* ---------- Beyond the sheet ---------- */

static void test_damaged_metadata(void)
{
    new_device();
    send_update(2U, 0U);
    reset_device("SOFT");
    command("CONFIRM LAB5");
    command("FAULT META");
    fake_log_clear();
    reset_device("PIN"); /* The record before: PENDING, attempt 1. */
    CHECK(fake_log_has("candidate=B state=PENDING attempt=2/3") && (g_fake_running == FW_SLOT_B));
    command("CONFIRM LAB5");
    command("FAULT META ALL");
    fake_log_clear();
    reset_device("PIN");
    CHECK(fake_log_has("metadata=DAMAGED") && fake_log_has("reason=META_RECOVERED"));
    CHECK((g_fake_running == FW_SLOT_B) && (state() == FW_STATE_CONFIRMED));
}

static void test_recovery_mode(void)
{
    fake_flash_reset();
    g_fake_key = false;
    fake_log_clear();
    reset_device("POR");
    CHECK((g_fake_started == 0U) && fake_log_has("recovery mode cause=NO_IMAGE target=A"));
    run_for(6000U);
    CHECK(fake_log_has("recovery mode waiting"));
    command("SELFTEST");
    CHECK(fake_log_has("UNKNOWN_COMMAND"));
    send_update(1U, 0U);
    CHECK(state() == FW_STATE_PENDING);
    reset_device("SOFT");
    CHECK(g_fake_running == FW_SLOT_A);
    command("BEGIN 2 1024 0"); /* First image not confirmed yet. */
    CHECK(state() == FW_STATE_PENDING);
    command("CONFIRM LAB5");
    CHECK(state() == FW_STATE_CONFIRMED);

    g_fake_key = true; /* Key held: the active slot stays protected here, too. */
    fake_log_clear();
    reset_device("PIN");
    CHECK((g_fake_started == 0U) && fake_log_has("recovery mode cause=KEY target=B"));
    g_fake_key = false;

    fake_flash_data(FLASH_AREA_SLOT_A)[600] = 0U; /* The only image is damaged. */
    reset_device("PIN");
    CHECK((g_fake_started == 0U) && fake_log_has("image=INVALID reason=CRC"));
}

/* The heart of the lab: wherever the power fails, a tested image must start. */
static void test_power_failure_at_every_operation(void)
{
    uint32_t cut = 0U;
    uint32_t started_new = 0U;

    for (;; cut++) {
        bool failed;

        new_device();
        fake_flash_cut_after(cut);
        send_update(2U, 0U);
        reset_device("SOFT");
        if (g_fake_running == FW_SLOT_B) {
            command("CONFIRM LAB5");
        }
        failed = fake_flash_power_failed();
        fake_flash_cut_after(FAKE_NO_CUT);

        reset_device("POR");
        CHECK(g_fake_running != FW_SLOT_NONE);
        CHECK(active_untouched());
        if (g_fake_running == FW_SLOT_B) {
            CHECK((state() == FW_STATE_PENDING) || (state() == FW_STATE_CONFIRMED));
            started_new++;
        }
        /* The device can always be updated afterwards. */
        if (state() == FW_STATE_PENDING) {
            command("CONFIRM LAB5");
        }
        send_update(3U, 0U);
        CHECK(state() == FW_STATE_PENDING);
        if (!failed) {
            break;
        }
    }
    CHECK((cut > 400U) && (started_new > 0U));
    printf("%lu cut positions, ", (unsigned long)cut);
}

int main(void)
{
    test_t1_normal_start();
    test_t2_valid_update();
    test_t3_bad_crc_and_missing_data();
    test_t4_sequence_and_bounds();
    test_t5_signature_reject();
    test_t6_rollback();
    test_t7_downgrade();
    test_begin_is_not_a_timeout();
    test_t8_status_in_every_state();
    test_damaged_metadata();
    test_recovery_mode();
    test_power_failure_at_every_operation();
    return check_report();
}
