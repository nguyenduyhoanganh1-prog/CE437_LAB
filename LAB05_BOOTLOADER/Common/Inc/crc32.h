/**
 * @file  crc32.h
 * @brief CRC-32 as in zlib and Python's zlib.crc32() (IEEE 802.3, reflected).
 *
 * It finds random errors only. Anybody can compute it, so it says nothing about
 * where a firmware comes from; that is the job of a signature.
 */
#ifndef CRC32_H
#define CRC32_H

#include <stdint.h>

/** @brief CRC of @p length bytes. Pass the last result to continue, 0 to begin. */
uint32_t crc32_update(uint32_t crc, const uint8_t *data, uint32_t length);

#endif /* CRC32_H */
