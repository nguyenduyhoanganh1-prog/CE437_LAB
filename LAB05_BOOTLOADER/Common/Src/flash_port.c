/**
 * @file  flash_port.c
 * @brief Erase, write and read the parts of the Flash an update may touch.
 */
#include "flash_port.h"

#include <stddef.h>
#include <string.h>

#include "flash_map.h"
#include "main.h"

#define WORD_SIZE (4U)

typedef struct {
    uint32_t address;
    uint32_t size;
    uint32_t sector; /* Every area is exactly one sector. */
} area_info_t;

static const area_info_t s_areas[FLASH_AREA_COUNT] = {
    [FLASH_AREA_META0] = {FLASH_MAP_META0_ADDRESS, FLASH_MAP_META_SIZE, FLASH_SECTOR_2},
    [FLASH_AREA_META1] = {FLASH_MAP_META1_ADDRESS, FLASH_MAP_META_SIZE, FLASH_SECTOR_3},
    [FLASH_AREA_SLOT_A] = {FLASH_MAP_SLOT_A_ADDRESS, FLASH_MAP_SLOT_SIZE, FLASH_SECTOR_5},
    [FLASH_AREA_SLOT_B] = {FLASH_MAP_SLOT_B_ADDRESS, FLASH_MAP_SLOT_SIZE, FLASH_SECTOR_6},
};

uint32_t flash_port_size(flash_area_t area)
{
    return ((uint32_t)area < (uint32_t)FLASH_AREA_COUNT) ? s_areas[area].size : 0U;
}

const uint8_t *flash_port_data(flash_area_t area)
{
    return ((uint32_t)area < (uint32_t)FLASH_AREA_COUNT)
               ? (const uint8_t *)s_areas[area].address : NULL;
}

/* The data cache may still hold the erased content of the words just written. */
static void flush_data_cache(void)
{
    __HAL_FLASH_DATA_CACHE_DISABLE();
    __HAL_FLASH_DATA_CACHE_RESET();
    __HAL_FLASH_DATA_CACHE_ENABLE();
}

app_error_t flash_port_erase(flash_area_t area)
{
    FLASH_EraseInitTypeDef erase = {
        .TypeErase = FLASH_TYPEERASE_SECTORS,
        .NbSectors = 1U,
        .VoltageRange = FLASH_VOLTAGE_RANGE_3, /* 2.7 to 3.6 V: 32 bits at a time. */
    };
    uint32_t bad_sector = 0U;
    HAL_StatusTypeDef status;

    if ((uint32_t)area >= (uint32_t)FLASH_AREA_COUNT) {
        return APP_ERR_PARAM;
    }
    erase.Sector = s_areas[area].sector;
    if (HAL_FLASH_Unlock() != HAL_OK) {
        return APP_ERR_HAL;
    }
    status = HAL_FLASHEx_Erase(&erase, &bad_sector);
    (void)HAL_FLASH_Lock();
    return (status == HAL_OK) ? APP_OK : APP_ERR_HAL;
}

app_error_t flash_port_write(flash_area_t area, uint32_t offset, const uint8_t *data,
                             uint32_t length)
{
    HAL_StatusTypeDef status = HAL_OK;
    uint32_t address;

    if (((uint32_t)area >= (uint32_t)FLASH_AREA_COUNT) || (data == NULL) || (length == 0U) ||
        ((offset % WORD_SIZE) != 0U) || ((length % WORD_SIZE) != 0U) ||
        (offset > s_areas[area].size) || (length > (s_areas[area].size - offset))) {
        return APP_ERR_PARAM;
    }

    address = s_areas[area].address + offset;
    if (HAL_FLASH_Unlock() != HAL_OK) {
        return APP_ERR_HAL;
    }
    for (uint32_t i = 0U; (i < length) && (status == HAL_OK); i += WORD_SIZE) {
        uint32_t word;

        (void)memcpy(&word, &data[i], WORD_SIZE);
        status = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address + i, word);
    }
    (void)HAL_FLASH_Lock();
    flush_data_cache();

    if ((status != HAL_OK) || (memcmp((const void *)address, data, length) != 0)) {
        return APP_ERR_HAL;
    }
    return APP_OK;
}
