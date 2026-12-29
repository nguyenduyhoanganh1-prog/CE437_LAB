/**
 * @file  test_sd_disk.c
 * @brief Host tests of sd_disk.c: every wait must end, also with a dead card.
 */
#include "check.h"
#include "sd_disk.h"
#include "sdio.h"

SD_HandleTypeDef hsd;

static uint32_t s_tick;
static uint32_t s_ready_at; /* The card is busy until then. */
static HAL_StatusTypeDef s_init_result;
static HAL_StatusTypeDef s_transfer_result;

uint32_t HAL_GetTick(void) { return s_tick++; }
HAL_StatusTypeDef HAL_SD_Init(SD_HandleTypeDef *sd) { (void)sd; return s_init_result; }

HAL_SD_CardStateTypeDef HAL_SD_GetCardState(SD_HandleTypeDef *sd)
{
    (void)sd;
    return (s_tick >= s_ready_at) ? HAL_SD_CARD_TRANSFER : HAL_SD_CARD_PROGRAMMING;
}

HAL_StatusTypeDef HAL_SD_GetCardInfo(SD_HandleTypeDef *sd, HAL_SD_CardInfoTypeDef *info)
{
    (void)sd;
    *info = (HAL_SD_CardInfoTypeDef){1000U, 512U};
    return HAL_OK;
}

HAL_StatusTypeDef HAL_SD_ReadBlocks(SD_HandleTypeDef *sd, uint8_t *data, uint32_t block,
                                    uint32_t count, uint32_t timeout)
{
    (void)sd; (void)data; (void)block; (void)count;
    CHECK(timeout <= 1000U);
    return s_transfer_result;
}

HAL_StatusTypeDef HAL_SD_WriteBlocks(SD_HandleTypeDef *sd, uint8_t *data, uint32_t block,
                                     uint32_t count, uint32_t timeout)
{
    return HAL_SD_ReadBlocks(sd, data, block, count, timeout);
}

int main(void)
{
    const Diskio_drvTypeDef *disk = &sd_disk_driver;
    BYTE sector[512] = {0};
    DWORD count = 0U;
    WORD size = 0U;
    uint32_t before;

    CHECK(disk->disk_status(0U) == STA_NOINIT);
    CHECK(disk->disk_read(0U, sector, 0U, 1U) == RES_NOTRDY);
    s_init_result = HAL_ERROR; /* No card. */
    CHECK(disk->disk_initialize(0U) == STA_NOINIT);

    s_init_result = HAL_OK;
    CHECK(disk->disk_initialize(0U) == 0U);
    CHECK(disk->disk_status(0U) == 0U);
    CHECK(disk->disk_read(0U, sector, 0U, 1U) == RES_OK);
    CHECK(disk->disk_ioctl(0U, GET_SECTOR_COUNT, &count) == RES_OK);
    CHECK(count == 1000U);
    CHECK(disk->disk_ioctl(0U, GET_SECTOR_SIZE, &size) == RES_OK);
    CHECK(size == 512U);
    CHECK(disk->disk_ioctl(0U, GET_BLOCK_SIZE, &count) == RES_OK);
    CHECK(disk->disk_ioctl(0U, 99U, &count) == RES_PARERR);

    s_ready_at = s_tick + 200U; /* A slow but good card. */
    CHECK(disk->disk_write(0U, sector, 0U, 1U) == RES_OK);

    s_transfer_result = HAL_ERROR;
    CHECK(disk->disk_write(0U, sector, 0U, 1U) == RES_ERROR);
    s_transfer_result = HAL_OK;

    s_ready_at = UINT32_MAX; /* The card never gets ready: give up after 500 ms. */
    before = s_tick;
    CHECK(disk->disk_write(0U, sector, 0U, 1U) == RES_ERROR);
    CHECK((s_tick - before) < 1500U);
    CHECK(disk->disk_status(0U) == STA_NOINIT);
    CHECK(disk->disk_ioctl(0U, CTRL_SYNC, NULL) == RES_NOTRDY);
    return check_report();
}
