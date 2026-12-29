/**
 * @file  ram_disk.c
 * @brief FatFs disk in the memory of the PC, for the host tests.
 */
#include "ram_disk.h"

#include <string.h>

#include "check.h"

#define SECTOR_SIZE  (512U)
#define SECTOR_COUNT (8192U) /* 4 MB. */

bool ram_disk_present = true;
bool ram_disk_write_fails;
unsigned ram_disk_inits;

static BYTE s_data[SECTOR_COUNT][SECTOR_SIZE];
static bool s_started;

static DSTATUS disk_init(BYTE lun)
{
    (void)lun;
    ram_disk_inits++;
    s_started = ram_disk_present;
    return s_started ? 0U : STA_NOINIT;
}

static DSTATUS disk_state(BYTE lun)
{
    (void)lun;
    return (s_started && ram_disk_present) ? 0U : STA_NOINIT;
}

static DRESULT disk_get(BYTE lun, BYTE *buffer, DWORD sector, UINT count)
{
    (void)lun;
    if (!ram_disk_present || ((sector + count) > SECTOR_COUNT)) {
        return RES_ERROR;
    }
    (void)memcpy(buffer, s_data[sector], (size_t)count * SECTOR_SIZE);
    return RES_OK;
}

static DRESULT disk_put(BYTE lun, const BYTE *buffer, DWORD sector, UINT count)
{
    (void)lun;
    if (!ram_disk_present || ram_disk_write_fails || ((sector + count) > SECTOR_COUNT)) {
        return RES_ERROR;
    }
    (void)memcpy(s_data[sector], buffer, (size_t)count * SECTOR_SIZE);
    return RES_OK;
}

static DRESULT disk_control(BYTE lun, BYTE command, void *buffer)
{
    (void)lun;
    if (command == GET_SECTOR_COUNT) {
        *(DWORD *)buffer = SECTOR_COUNT;
    } else if (command == GET_SECTOR_SIZE) {
        *(WORD *)buffer = SECTOR_SIZE;
    } else if (command == GET_BLOCK_SIZE) {
        *(DWORD *)buffer = 1U;
    }
    return RES_OK;
}

const Diskio_drvTypeDef ram_disk_driver = {disk_init, disk_state, disk_get, disk_put, disk_control};

void ram_disk_format(void)
{
    static BYTE work[4096];
    static char path[4] = "0:/";

    (void)FATFS_UnLinkDriver(path);
    (void)FATFS_LinkDriver(&ram_disk_driver, path);
    CHECK(f_mkfs(path, FM_ANY, 0U, work, sizeof(work)) == FR_OK);
}

/* On the kit this is in the generated fatfs.c. */
DWORD get_fattime(void)
{
    return ((DWORD)46U << 25U) | ((DWORD)1U << 21U) | ((DWORD)1U << 16U);
}
