/**
 * @file  flash_map.h
 * @brief Flash layout of Lab 5, shared by boot manager, application and tests.
 *
 * Sector sizes from RM0090, table "Flash module organization" (1 MB device):
 * sectors 0-3 have 16 KB, sector 4 has 64 KB, sectors 5-11 have 128 KB. An erase
 * always takes a whole sector, so every area below starts and ends on one.
 *
 *   sector 0-1  0x08000000   32 KB  boot manager, never erased by software
 *   sector 2    0x08008000   16 KB  metadata journal 0
 *   sector 3    0x0800C000   16 KB  metadata journal 1
 *   sector 4    0x08010000   64 KB  not used
 *   sector 5    0x08020000  128 KB  slot A
 *   sector 6    0x08040000  128 KB  slot B
 *   sector 7-11 0x08060000  640 KB  not used
 *
 * The linker scripts repeat these numbers; the map files show the result.
 */
#ifndef FLASH_MAP_H
#define FLASH_MAP_H

#include <stdint.h>

#define FLASH_MAP_BOOT_ADDRESS   (0x08000000UL)
#define FLASH_MAP_BOOT_SIZE      (0x8000UL)
#define FLASH_MAP_META0_ADDRESS  (0x08008000UL)
#define FLASH_MAP_META1_ADDRESS  (0x0800C000UL)
#define FLASH_MAP_META_SIZE      (0x4000UL)
#define FLASH_MAP_SLOT_A_ADDRESS (0x08020000UL)
#define FLASH_MAP_SLOT_B_ADDRESS (0x08040000UL)
#define FLASH_MAP_SLOT_SIZE      (0x20000UL)

/** The image header is followed by the vector table. VTOR of a Cortex-M4 with 98
 *  vectors needs an alignment of 512 bytes, so the header takes 512 bytes. */
#define FLASH_MAP_HEADER_SIZE (0x200UL)

/** SRAM1 + SRAM2 of the STM32F405. The stack pointer may point just behind it. */
#define FLASH_MAP_RAM_START (0x20000000UL)
#define FLASH_MAP_RAM_END   (0x20020000UL)

/** The two places an application can run from. */
typedef enum { FW_SLOT_A = 0, FW_SLOT_B, FW_SLOT_COUNT, FW_SLOT_NONE = FW_SLOT_COUNT } fw_slot_t;

/** @brief Start address of a slot. */
static inline uint32_t flash_map_slot_address(fw_slot_t slot)
{
    return (slot == FW_SLOT_B) ? FLASH_MAP_SLOT_B_ADDRESS : FLASH_MAP_SLOT_A_ADDRESS;
}

/** @brief The other slot. */
static inline fw_slot_t flash_map_other_slot(fw_slot_t slot)
{
    return (slot == FW_SLOT_A) ? FW_SLOT_B : FW_SLOT_A;
}

/** @brief 'A', 'B' or '-'. */
static inline char flash_map_slot_name(fw_slot_t slot)
{
    return (slot == FW_SLOT_A) ? 'A' : ((slot == FW_SLOT_B) ? 'B' : '-');
}

#endif /* FLASH_MAP_H */
