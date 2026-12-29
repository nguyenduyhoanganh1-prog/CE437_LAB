/**
 * @file  crc32.c
 * @brief CRC-32 (IEEE 802.3, reflected), four bits per step: 64 bytes of table.
 */
#include "crc32.h"

#define NIBBLE_BITS (4U)
#define NIBBLE_MASK (0x0FU)

static const uint32_t s_table[16] = {
    0x00000000U, 0x1DB71064U, 0x3B6E20C8U, 0x26D930ACU, 0x76DC4190U, 0x6B6B51F4U,
    0x4DB26158U, 0x5005713CU, 0xEDB88320U, 0xF00F9344U, 0xD6D6A3E8U, 0xCB61B38CU,
    0x9B64C2B0U, 0x86D3D2D4U, 0xA00AE278U, 0xBDBDF21CU,
};

uint32_t crc32_update(uint32_t crc, const uint8_t *data, uint32_t length)
{
    crc = ~crc;
    for (uint32_t i = 0U; i < length; i++) {
        crc ^= data[i];
        crc = (crc >> NIBBLE_BITS) ^ s_table[crc & NIBBLE_MASK];
        crc = (crc >> NIBBLE_BITS) ^ s_table[crc & NIBBLE_MASK];
    }
    return ~crc;
}
