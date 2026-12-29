/**
 * @file  uds.c
 * @brief UDS helpers shared by the client and the server.
 */
#include "uds.h"

#include <stddef.h>

#define BITS_PER_BYTE (8U)

const char *uds_nrc_text(uds_nrc_t nrc)
{
    static const struct {
        uds_nrc_t nrc;
        const char *text;
    } table[] = {
        {UDS_NRC_NONE, "none"},
        {UDS_NRC_SERVICE_NOT_SUPPORTED, "service not supported"},
        {UDS_NRC_SUB_FUNCTION_NOT_SUPPORTED, "sub-function not supported"},
        {UDS_NRC_WRONG_LENGTH, "wrong length"},
        {UDS_NRC_CONDITIONS_NOT_CORRECT, "conditions not correct"},
        {UDS_NRC_SEQUENCE_ERROR, "no seed requested"},
        {UDS_NRC_OUT_OF_RANGE, "DID not supported"},
        {UDS_NRC_ACCESS_DENIED, "security access denied"},
        {UDS_NRC_INVALID_KEY, "invalid key"},
        {UDS_NRC_DELAY_NOT_EXPIRED, "lockout not over"},
    };

    for (size_t i = 0U; i < (sizeof(table) / sizeof(table[0])); i++) {
        if (table[i].nrc == nrc) {
            return table[i].text;
        }
    }
    return "?";
}

void uds_key_from_seed(const uint8_t seed[UDS_SEED_SIZE], uint8_t key[UDS_SEED_SIZE])
{
    for (size_t i = 0U; i < UDS_SEED_SIZE; i++) {
        key[i] = (uint8_t)(seed[i] + 1U);
    }
}

uint16_t uds_get_u16(const uint8_t *bytes)
{
    return (uint16_t)(((uint16_t)bytes[0] << BITS_PER_BYTE) | bytes[1]);
}

void uds_put_u16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)(value >> BITS_PER_BYTE);
    bytes[1] = (uint8_t)value;
}
