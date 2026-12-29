/**
 * @file  storage_port.c
 * @brief CSV file 0:/ADC_LOG.CSV on the microSD card (FatFs).
 */
#include "storage_port.h"

#include <stdbool.h>
#include <string.h>

#include "dwt_clock.h"
#include "perf.h"

#define MOUNT_NOW (1U)

static FATFS s_volume;
static FIL s_file;
static const Diskio_drvTypeDef *s_driver;
static char s_path[4] = "0:/";
static storage_status_t s_status;
static uint32_t s_unsynced; /* Rows since the last f_sync(). */
static uint32_t s_tried_ms;
static bool s_try_now;

static void fail(const char *action, FRESULT code)
{
    s_status.state = STORAGE_ERROR;
    s_status.action = action;
    s_status.code = code;
    s_status.errors++;
    (void)f_mount(NULL, s_path, 0U); /* Forgets the open file as well. */
}

static bool write_text(const char *text, size_t length)
{
    UINT written = 0U;
    FRESULT result = f_write(&s_file, text, (UINT)length, &written);

    if ((result == FR_OK) && (written != length)) {
        result = FR_DENIED; /* Card full. */
    }
    if (result != FR_OK) {
        fail("write", result);
        return false;
    }
    return true;
}

static bool sync_file(void)
{
    const uint32_t start = dwt_clock_cycles();
    const FRESULT result = f_sync(&s_file);

    perf_add(PERF_SYNC, dwt_clock_cycles() - start);
    if (result != FR_OK) {
        fail("sync", result);
        return false;
    }
    s_unsynced = 0U;
    return true;
}

/* diskio.c starts a card only once per linked driver. Linking again makes sure
 * that a card inserted later, or a different one, is started as well. */
static bool link_driver(void)
{
    (void)FATFS_UnLinkDriver(s_path); /* Fails if nothing is linked, which is fine. */
    return (FATFS_LinkDriver(s_driver, s_path) == 0U);
}

static void open_file(void)
{
    FRESULT result;

    if (!link_driver()) {
        fail("link", FR_INVALID_DRIVE);
        return;
    }
    result = f_mount(&s_volume, s_path, MOUNT_NOW);

    if (result != FR_OK) {
        fail("mount", result);
        return;
    }
    result = f_open(&s_file, STORAGE_FILE_NAME, FA_OPEN_APPEND | FA_WRITE);
    if (result != FR_OK) {
        fail("open", result);
        return;
    }
    if (f_size(&s_file) == 0U) { /* New file. */
        if (!write_text(RECORD_CSV_HEADER, sizeof(RECORD_CSV_HEADER) - 1U)) {
            return;
        }
    }
    if (sync_file()) {
        s_status.state = STORAGE_OK;
        s_status.code = FR_OK;
        s_status.action = "";
    }
}

app_error_t storage_port_init(const Diskio_drvTypeDef *driver, uint32_t now_ms)
{
    if (driver == NULL) {
        return APP_ERR_PARAM;
    }
    s_status = (storage_status_t){.state = STORAGE_ERROR, .action = "", .sync_rows = STORAGE_SYNC_ROWS};
    s_unsynced = 0U;
    s_tried_ms = now_ms;
    s_try_now = true;

    s_driver = driver; /* Takes the place of the driver linked by MX_FATFS_Init(). */
    return APP_OK;
}

void storage_port_process(uint32_t now_ms)
{
    if (s_status.state != STORAGE_ERROR) {
        return;
    }
    if (!s_try_now && ((uint32_t)(now_ms - s_tried_ms) < STORAGE_RETRY_MS)) {
        return;
    }
    s_try_now = false;
    s_tried_ms = now_ms;
    open_file();
}

void storage_port_write(const record_t *record)
{
    char line[RECORD_CSV_LINE_MAX];
    const uint32_t start = dwt_clock_cycles();
    size_t length;

    if (s_status.state == STORAGE_ERROR) {
        s_status.rows_lost++;
        return;
    }
    if (s_status.state == STORAGE_STOPPED) {
        return;
    }
    length = record_to_csv(record, line, sizeof(line));
    if ((length == 0U) || !write_text(line, length)) {
        s_status.rows_lost++;
        return;
    }
    perf_add(PERF_CSV_LINE, dwt_clock_cycles() - start);
    s_status.rows++;
    s_unsynced++;
    if (s_unsynced >= s_status.sync_rows) {
        (void)sync_file(); /* A failure is in the status. */
    }
}

void storage_port_stop(void)
{
    FRESULT result;

    if (s_status.state == STORAGE_OK) {
        result = f_close(&s_file); /* Includes f_sync(). */
        if (result != FR_OK) {
            fail("close", result);
            return;
        }
        (void)f_mount(NULL, s_path, 0U);
    }
    s_unsynced = 0U;
    s_status.state = STORAGE_STOPPED;
}

void storage_port_restart(void)
{
    if (s_status.state != STORAGE_OK) {
        s_status.state = STORAGE_ERROR;
        s_try_now = true;
    }
}

app_error_t storage_port_set_sync(uint32_t rows)
{
    if ((rows == 0U) || (rows > STORAGE_SYNC_ROWS_MAX)) {
        return APP_ERR_PARAM;
    }
    s_status.sync_rows = rows;
    return APP_OK;
}

void storage_port_get_status(storage_status_t *status)
{
    if (status != NULL) {
        *status = s_status;
    }
}

const char *storage_port_code_name(FRESULT code)
{
    static const char *const names[] = {
        "OK", "DISK_ERR", "INT_ERR", "NOT_READY", "NO_FILE", "NO_PATH", "INVALID_NAME", "DENIED",
        "EXIST", "INVALID_OBJECT", "WRITE_PROTECTED", "INVALID_DRIVE", "NOT_ENABLED",
        "NO_FILESYSTEM",
    };

    return ((uint32_t)code < (sizeof(names) / sizeof(names[0]))) ? names[code] : "OTHER";
}
