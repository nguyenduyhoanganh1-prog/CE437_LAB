/**
 * @file  test_storage.c
 * @brief Host tests of storage_port.c with the real FatFs on a RAM disk.
 */
#include <string.h>

#include "check.h"
#include "ram_disk.h"
#include "storage_port.h"

static char s_text[200000];

uint32_t dwt_clock_cycles(void) { return 0U; }

static storage_status_t status(void)
{
    storage_status_t result;

    storage_port_get_status(&result);
    return result;
}

static void write_rows(uint32_t first, uint32_t count)
{
    for (uint32_t i = 0U; i < count; i++) {
        const record_t record = {(first + i) * 100U,
                                 {{2048U, 2037U, 1641U, SIGNAL_OK}, {820U, 814U, 656U, SIGNAL_OK}}};

        storage_port_write(&record);
    }
}

/* Read the file like a PC does: a fresh mount sees only what was synchronised. */
static size_t read_back(void)
{
    static FATFS volume;
    FIL file;
    UINT length = 0U;

    CHECK(f_mount(&volume, "0:/", 1U) == FR_OK);
    CHECK(f_open(&file, STORAGE_FILE_NAME, FA_READ) == FR_OK);
    CHECK(f_read(&file, s_text, sizeof(s_text) - 1U, &length) == FR_OK);
    s_text[length] = '\0';
    (void)f_close(&file);
    (void)f_mount(NULL, "0:/", 0U);
    return length;
}

static uint32_t count_lines(void)
{
    uint32_t lines = 0U;

    for (const char *p = s_text; *p != '\0'; p++) {
        lines += (*p == '\n') ? 1U : 0U;
    }
    return lines;
}

static uint32_t count_headers(void)
{
    uint32_t headers = 0U;

    for (const char *p = strstr(s_text, "t_ms"); p != NULL; p = strstr(p + 1, "t_ms")) {
        headers++;
    }
    return headers;
}

static void begin(void)
{
    ram_disk_present = true;
    ram_disk_write_fails = false;
    ram_disk_format();
    CHECK(storage_port_init(&ram_disk_driver, 0U) == APP_OK);
    storage_port_process(0U);
}

static void test_one_minute(void)
{
    begin();
    CHECK(status().state == STORAGE_OK);
    write_rows(0U, 600U); /* T6: one minute. */
    CHECK(status().rows == 600U);
    storage_port_stop();
    CHECK(status().state == STORAGE_STOPPED);
    (void)read_back();
    CHECK(count_lines() == 601U);
    CHECK(strncmp(s_text, RECORD_CSV_HEADER, sizeof(RECORD_CSV_HEADER) - 1U) == 0);
    CHECK(strstr(s_text, "\n59900,2048,2037,1641,OK,820,814,656,OK\r\n") != NULL);
}

static void test_append_after_restart(void)
{
    begin();
    write_rows(0U, 10U);
    storage_port_stop();
    write_rows(10U, 5U); /* Stopped: not written, not an error. */
    CHECK(status().rows_lost == 0U);
    storage_port_restart();
    storage_port_process(1U);
    CHECK(status().state == STORAGE_OK);
    write_rows(20U, 10U);
    storage_port_stop();
    (void)read_back();
    CHECK(count_headers() == 1U);
    CHECK(count_lines() == 21U);
}

/* Power failure: everything up to the last f_sync() must be in the file. */
static void test_sync_every_50_rows(void)
{
    begin();
    write_rows(0U, 120U);
    (void)read_back();
    CHECK(count_lines() >= 101U);

    begin();
    CHECK(storage_port_set_sync(1U) == APP_OK);
    write_rows(0U, 7U);
    (void)read_back();
    CHECK(count_lines() == 8U);
    CHECK(storage_port_set_sync(0U) == APP_ERR_PARAM);
}

static void test_no_card_then_card(void)
{
    begin();
    storage_port_stop();
    ram_disk_present = false;
    CHECK(storage_port_init(&ram_disk_driver, 0U) == APP_OK);
    storage_port_process(0U);
    CHECK(status().state == STORAGE_ERROR);
    CHECK(status().code == FR_NOT_READY);
    CHECK(strcmp(status().action, "mount") == 0);
    write_rows(0U, 3U);
    CHECK(status().rows_lost == 3U);
    storage_port_process(STORAGE_RETRY_MS - 1U); /* Too early: no new attempt. */
    CHECK(status().errors == 1U);
    ram_disk_present = true;
    storage_port_process(STORAGE_RETRY_MS);
    CHECK(status().state == STORAGE_OK);
}

static void test_write_error_and_recovery(void)
{
    unsigned inits;

    begin();
    write_rows(0U, 20U);
    ram_disk_write_fails = true;
    write_rows(20U, 100U);
    CHECK(status().state == STORAGE_ERROR);
    CHECK(status().code == FR_DISK_ERR);
    CHECK(status().errors == 1U); /* One failure, not one per row. */
    CHECK(status().rows_lost > 0U);
    ram_disk_write_fails = false;
    inits = ram_disk_inits;
    storage_port_process(STORAGE_RETRY_MS);
    CHECK(status().state == STORAGE_OK);
    CHECK(ram_disk_inits > inits); /* The card itself was started again. */
    write_rows(200U, 10U);
    storage_port_stop();
    (void)read_back();
    CHECK(count_headers() == 1U);
    CHECK(strstr(s_text, "\n20900,") != NULL);
}

int main(void)
{
    CHECK(storage_port_init(NULL, 0U) == APP_ERR_PARAM);
    CHECK(strcmp(storage_port_code_name(FR_NOT_READY), "NOT_READY") == 0);
    CHECK(strcmp(storage_port_code_name(FR_NO_FILESYSTEM), "NO_FILESYSTEM") == 0);
    CHECK(strcmp(storage_port_code_name(FR_TIMEOUT), "OTHER") == 0);
    test_one_minute();
    test_append_after_restart();
    test_sync_every_50_rows();
    test_no_card_then_card();
    test_write_error_and_recovery();
    return check_report();
}
