/**
 * @file  crc8_j1850.h
 * @brief CRC-8 SAE J1850 (poly 0x1D, init 0xFF, xorout 0xFF, no reflection).
 */
#ifndef CRC8_J1850_H
#define CRC8_J1850_H

#include <stddef.h>
#include <stdint.h>

#include "app_error.h"

/**
 * @brief Compute the CRC-8 SAE J1850 of a buffer.
 *
 * @param[in]  data    Bytes to process, first byte first.
 * @param[in]  length  Number of bytes, must be greater than zero.
 * @param[out] crc_out Result. Left untouched on error.
 *
 * @return APP_OK, or APP_ERR_PARAM on a NULL pointer or zero length.
 */
app_error_t crc8_j1850_compute(const uint8_t *data, size_t length, uint8_t *crc_out);

#endif /* CRC8_J1850_H */
