/**
 * @file  metadata.c
 * @brief Journal of the boot metadata in two Flash sectors.
 */
#include "metadata.h"

#include <stddef.h>
#include <string.h>

#include "crc32.h"
#include "flash_port.h"

#define RECORD_MAGIC   (0x4154454DUL) /* "META" */
#define RECORD_COUNT   (FLASH_MAP_META_SIZE / sizeof(record_t))
#define ERASED_BYTE    (0xFFU)
#define WRITE_ATTEMPTS (3U)

/* Fixed layout in the Flash: only 32-bit fields, 64 bytes. */
typedef struct {
    uint32_t magic;
    uint32_t counter;
    uint32_t state;
    uint32_t active;
    uint32_t candidate;
    uint32_t attempt;
    uint32_t reason;
    uint32_t boot_version;
    uint32_t version[FW_SLOT_COUNT];
    uint32_t reserved[5];
    uint32_t crc; /* Written last: an incomplete record is never valid. */
} record_t;

_Static_assert(sizeof(record_t) == 64U, "Unexpected record layout");

static flash_area_t s_area; /* Sector of the newest record. */
static uint32_t s_next;     /* First free place in it. */
static bool s_blank;        /* No record has ever been written. */

static uint32_t record_crc(const record_t *record)
{
    return crc32_update(0U, (const uint8_t *)record, offsetof(record_t, crc));
}

static bool record_is_valid(const record_t *record)
{
    return (record->magic == RECORD_MAGIC) && (record->crc == record_crc(record)) &&
           (record->state < (uint32_t)FW_STATE_COUNT) &&
           (record->active <= (uint32_t)FW_SLOT_NONE) &&
           (record->candidate <= (uint32_t)FW_SLOT_NONE) &&
           (record->reason < (uint32_t)FW_REASON_COUNT);
}

static bool is_erased(const uint8_t *data, size_t length)
{
    for (size_t i = 0U; i < length; i++) {
        if (data[i] != ERASED_BYTE) {
            return false;
        }
    }
    return true;
}

static metadata_t from_record(const record_t *record)
{
    return (metadata_t){
        .state = (fw_state_t)record->state,
        .active = (fw_slot_t)record->active,
        .candidate = (fw_slot_t)record->candidate,
        .attempt = record->attempt,
        .reason = (fw_reason_t)record->reason,
        .boot_version = record->boot_version,
        .version = {record->version[FW_SLOT_A], record->version[FW_SLOT_B]},
        .counter = record->counter,
    };
}

static record_t to_record(const metadata_t *metadata)
{
    record_t record = {
        .magic = RECORD_MAGIC,
        .counter = metadata->counter,
        .state = (uint32_t)metadata->state,
        .active = (uint32_t)metadata->active,
        .candidate = (uint32_t)metadata->candidate,
        .attempt = metadata->attempt,
        .reason = (uint32_t)metadata->reason,
        .boot_version = metadata->boot_version,
        .version = {metadata->version[FW_SLOT_A], metadata->version[FW_SLOT_B]},
    };

    record.crc = record_crc(&record);
    return record;
}

/* Search one sector. Returns true if it holds a newer record than the best one. */
static bool scan_area(flash_area_t area, metadata_t *best, bool found, uint32_t *next)
{
    const uint8_t *data = flash_port_data(area);
    bool newer = false;

    *next = 0U;
    for (uint32_t i = 0U; i < RECORD_COUNT; i++) {
        record_t record;

        if (is_erased(&data[i * sizeof(record)], sizeof(record))) {
            continue;
        }
        *next = i + 1U; /* Never write over a used place, valid or not. */
        (void)memcpy(&record, &data[i * sizeof(record)], sizeof(record));
        if (record_is_valid(&record) &&
            (!(found || newer) || ((int32_t)(record.counter - best->counter) > 0))) {
            *best = from_record(&record);
            newer = true;
        }
    }
    return newer;
}

bool metadata_load(metadata_t *metadata)
{
    bool found = false;

    if (metadata == NULL) {
        return false;
    }
    *metadata = (metadata_t){
        .state = FW_STATE_IDLE, .active = FW_SLOT_NONE, .candidate = FW_SLOT_NONE,
    };
    s_area = FLASH_AREA_META1; /* "Full", so the first record erases sector META0. */
    s_next = RECORD_COUNT;
    s_blank = true;

    for (uint32_t i = 0U; i < 2U; i++) {
        const flash_area_t area = (i == 0U) ? FLASH_AREA_META0 : FLASH_AREA_META1;
        uint32_t next;

        if (scan_area(area, metadata, found, &next)) {
            found = true;
            s_area = area;
            s_next = next;
        }
        if (next > 0U) {
            s_blank = false;
        }
    }
    return found;
}

bool metadata_is_blank(void)
{
    return s_blank;
}

static app_error_t change_sector(void)
{
    const flash_area_t other =
        (s_area == FLASH_AREA_META0) ? FLASH_AREA_META1 : FLASH_AREA_META0;
    const app_error_t result = flash_port_erase(other);

    if (result == APP_OK) {
        s_area = other;
        s_next = 0U;
    }
    return result;
}

app_error_t metadata_save(metadata_t *metadata)
{
    record_t record;

    if (metadata == NULL) {
        return APP_ERR_PARAM;
    }
    metadata->counter++;
    record = to_record(metadata);

    for (uint32_t i = 0U; i < WRITE_ATTEMPTS; i++) {
        if ((s_next >= RECORD_COUNT) && (change_sector() != APP_OK)) {
            return APP_ERR_HAL;
        }
        s_next++;
        if (flash_port_write(s_area, (s_next - 1U) * sizeof(record), (const uint8_t *)&record,
                             sizeof(record)) == APP_OK) {
            s_blank = false;
            return APP_OK;
        }
    }
    return APP_ERR_HAL;
}

/* Programming can only clear bits, so zeros can be written over any record. */
static app_error_t destroy_record(flash_area_t area, uint32_t index)
{
    static const uint8_t zeros[sizeof(record_t)] = {0};

    return flash_port_write(area, index * sizeof(record_t), zeros, sizeof(zeros));
}

app_error_t metadata_damage(bool all)
{
    if (!all) {
        return s_blank ? APP_ERR_STATE : destroy_record(s_area, s_next - 1U);
    }
    for (uint32_t i = 0U; i < RECORD_COUNT; i++) {
        if ((destroy_record(FLASH_AREA_META0, i) != APP_OK) ||
            (destroy_record(FLASH_AREA_META1, i) != APP_OK)) {
            return APP_ERR_HAL;
        }
    }
    return APP_OK;
}

const char *fw_state_name(fw_state_t state)
{
    static const char *const names[FW_STATE_COUNT] = {
        [FW_STATE_IDLE] = "IDLE",           [FW_STATE_RECEIVING] = "RECEIVING",
        [FW_STATE_VERIFIED] = "VERIFIED",   [FW_STATE_PENDING] = "PENDING",
        [FW_STATE_CONFIRMED] = "CONFIRMED", [FW_STATE_ROLLBACK] = "ROLLBACK",
    };

    return ((uint32_t)state < (uint32_t)FW_STATE_COUNT) ? names[state] : "?";
}
