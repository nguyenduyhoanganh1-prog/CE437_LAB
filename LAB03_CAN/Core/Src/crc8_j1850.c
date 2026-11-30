/**
 * @file  crc8_j1850.c
 * @brief CRC-8 SAE J1850, bitwise implementation.
 *
 * Bitwise is used instead of a 256-byte lookup table: only 7 bytes are
 * processed per frame, so clarity matters more than speed here.
 */
#include "crc8_j1850.h"

#define CRC8_J1850_POLY    (0x1DU)
#define CRC8_J1850_INIT    (0xFFU)
#define CRC8_J1850_XOR_OUT (0xFFU)
#define CRC8_J1850_MSB     (0x80U)
#define CRC8_BITS_PER_BYTE (8U)

/* Shift one byte through the CRC register, MSB first. */
static uint8_t crc8_j1850_update(uint8_t crc, uint8_t byte)
{
    uint8_t reg = (uint8_t)(crc ^ byte);

    for (uint8_t bit = 0U; bit < CRC8_BITS_PER_BYTE; bit++) {
        if ((reg & CRC8_J1850_MSB) != 0U) {
            reg = (uint8_t)((uint8_t)(reg << 1U) ^ CRC8_J1850_POLY);
        } else {
            reg = (uint8_t)(reg << 1U);
        }
    }

    return reg;
}

app_error_t crc8_j1850_compute(const uint8_t *data, size_t length, uint8_t *crc_out)
{
    uint8_t crc = CRC8_J1850_INIT;

    if ((data == NULL) || (crc_out == NULL) || (length == 0U)) {
        return APP_ERR_PARAM;
    }

    for (size_t i = 0U; i < length; i++) {
        crc = crc8_j1850_update(crc, data[i]);
    }

    *crc_out = (uint8_t)(crc ^ CRC8_J1850_XOR_OUT);
    return APP_OK;
}
