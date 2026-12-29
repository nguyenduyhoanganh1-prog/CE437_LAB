/* CRC-8 SAE J1850 (poly 0x1D, init 0xFF, xorout 0xFF, no reflection). */
#ifndef CRC8_J1850_H
#define CRC8_J1850_H

#include <stddef.h>
#include <stdint.h>

#include "app_error.h"

/* Compute the CRC-8 SAE J1850 of a buffer. */
app_error_t crc8_j1850_compute(const uint8_t *data, size_t length, uint8_t *crc_out);

#endif /* CRC8_J1850_H */
