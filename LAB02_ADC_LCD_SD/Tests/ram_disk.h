/**
 * @file  ram_disk.h
 * @brief FatFs disk in the memory of the PC, for the host tests.
 */
#ifndef RAM_DISK_H
#define RAM_DISK_H

#include <stdbool.h>

#include "ff_gen_drv.h"

extern const Diskio_drvTypeDef ram_disk_driver;
extern bool ram_disk_present;      /**< false: like an empty slot. */
extern bool ram_disk_write_fails;  /**< true: every write gives an error. */
extern unsigned ram_disk_inits;    /**< Calls of disk_initialize(). */

/** @brief Make an empty FAT volume. The drive must not be mounted. */
void ram_disk_format(void);

#endif /* RAM_DISK_H */
