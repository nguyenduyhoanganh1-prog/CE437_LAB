/**
 * @file  sdio.h
 * @brief Host-test fake of the CubeMX sdio.h. NOT part of the firmware build.
 */
#ifndef FAKE_SDIO_H
#define FAKE_SDIO_H

#include <stdint.h>

typedef enum { HAL_OK = 0, HAL_ERROR = 1, HAL_BUSY = 2, HAL_TIMEOUT = 3 } HAL_StatusTypeDef;
typedef struct { uint32_t unused; } SD_HandleTypeDef;
typedef struct { uint32_t LogBlockNbr; uint32_t LogBlockSize; } HAL_SD_CardInfoTypeDef;
typedef uint32_t HAL_SD_CardStateTypeDef;

#define HAL_SD_CARD_TRANSFER    (4U)
#define HAL_SD_CARD_PROGRAMMING (7U)

extern SD_HandleTypeDef hsd;

uint32_t HAL_GetTick(void);
HAL_StatusTypeDef HAL_SD_Init(SD_HandleTypeDef *sd);
HAL_SD_CardStateTypeDef HAL_SD_GetCardState(SD_HandleTypeDef *sd);
HAL_StatusTypeDef HAL_SD_GetCardInfo(SD_HandleTypeDef *sd, HAL_SD_CardInfoTypeDef *info);
HAL_StatusTypeDef HAL_SD_ReadBlocks(SD_HandleTypeDef *sd, uint8_t *data, uint32_t block,
                                    uint32_t count, uint32_t timeout);
HAL_StatusTypeDef HAL_SD_WriteBlocks(SD_HandleTypeDef *sd, uint8_t *data, uint32_t block,
                                     uint32_t count, uint32_t timeout);

#endif /* FAKE_SDIO_H */
