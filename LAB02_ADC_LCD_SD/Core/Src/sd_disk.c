/**
 * @file  sd_disk.c
 * @brief FatFs disk driver for the SDIO card with a time limit on every wait.
 */
#include "sd_disk.h"

#include <stdbool.h>

#include "sdio.h"

#define TRANSFER_TIMEOUT_MS (500U) /* Cards may take up to 250 ms for one write. */

static volatile DSTATUS s_status = STA_NOINIT;

/* Wait until the card has finished the last write and accepts new commands. */
static bool wait_ready(void)
{
    const uint32_t start = HAL_GetTick();

    while (HAL_SD_GetCardState(&hsd) != HAL_SD_CARD_TRANSFER) {
        if ((uint32_t)(HAL_GetTick() - start) >= TRANSFER_TIMEOUT_MS) {
            s_status = STA_NOINIT; /* The next f_mount() starts the card again. */
            return false;
        }
    }
    return true;
}

static DSTATUS disk_init(BYTE lun)
{
    (void)lun;
    s_status = STA_NOINIT;
    if ((HAL_SD_Init(&hsd) == HAL_OK) && wait_ready()) {
        s_status = 0U;
    }
    return s_status;
}

static DSTATUS disk_state(BYTE lun)
{
    (void)lun;
    return s_status;
}

static DRESULT disk_read_blocks(BYTE lun, BYTE *buffer, DWORD sector, UINT count)
{
    (void)lun;
    if ((s_status & STA_NOINIT) != 0U) {
        return RES_NOTRDY;
    }
    if (HAL_SD_ReadBlocks(&hsd, buffer, sector, count, TRANSFER_TIMEOUT_MS) != HAL_OK) {
        return RES_ERROR;
    }
    return wait_ready() ? RES_OK : RES_ERROR;
}

static DRESULT disk_write_blocks(BYTE lun, const BYTE *buffer, DWORD sector, UINT count)
{
    (void)lun;
    if ((s_status & STA_NOINIT) != 0U) {
        return RES_NOTRDY;
    }
    if (HAL_SD_WriteBlocks(&hsd, (uint8_t *)buffer, sector, count, TRANSFER_TIMEOUT_MS) != HAL_OK) {
        return RES_ERROR;
    }
    return wait_ready() ? RES_OK : RES_ERROR;
}

static DRESULT disk_control(BYTE lun, BYTE command, void *buffer)
{
    HAL_SD_CardInfoTypeDef info;

    (void)lun;
    if ((s_status & STA_NOINIT) != 0U) {
        return RES_NOTRDY;
    }
    if (command == CTRL_SYNC) {
        return wait_ready() ? RES_OK : RES_ERROR;
    }
    if (HAL_SD_GetCardInfo(&hsd, &info) != HAL_OK) {
        return RES_ERROR;
    }
    switch (command) {
    case GET_SECTOR_COUNT:
        *(DWORD *)buffer = info.LogBlockNbr;
        return RES_OK;
    case GET_SECTOR_SIZE:
        *(WORD *)buffer = (WORD)info.LogBlockSize;
        return RES_OK;
    case GET_BLOCK_SIZE:
        *(DWORD *)buffer = 1U; /* Unknown erase block size. */
        return RES_OK;
    default:
        return RES_PARERR;
    }
}

const Diskio_drvTypeDef sd_disk_driver = {
    disk_init, disk_state, disk_read_blocks, disk_write_blocks, disk_control,
};
