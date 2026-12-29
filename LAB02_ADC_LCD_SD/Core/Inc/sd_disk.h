/**
 * @file  sd_disk.h
 * @brief FatFs disk driver for the SDIO card with a time limit on every wait.
 *
 * It replaces SD_Driver of the generated sd_diskio.c, which waits for the card
 * in an endless loop: a card that fails or is pulled out would stop the ADC
 * processing for ever. A missing card is detected by its missing answer, so the
 * card-detect switch (PC13), which not every module connects, is not needed.
 */
#ifndef SD_DISK_H
#define SD_DISK_H

#include "ff_gen_drv.h"

extern const Diskio_drvTypeDef sd_disk_driver;

#endif /* SD_DISK_H */
