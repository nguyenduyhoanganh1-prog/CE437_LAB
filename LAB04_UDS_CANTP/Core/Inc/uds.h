/**
 * @file  uds.h
 * @brief UDS constants and helpers shared by the client and the server.
 */
#ifndef UDS_H
#define UDS_H

#include <stdint.h>

#define UDS_SID_READ_DID        (0x22U)
#define UDS_SID_SECURITY_ACCESS (0x27U)
#define UDS_SID_WRITE_DID       (0x2EU)
#define UDS_SID_NEGATIVE        (0x7FU)
#define UDS_POSITIVE_OFFSET     (0x40U) /* Added to the SID in a positive response. */

#define UDS_SUB_REQUEST_SEED (0x01U)
#define UDS_SUB_SEND_KEY     (0x02U)

#define UDS_SEED_SIZE       (4U)
#define UDS_DID_HEADER_SIZE (3U) /* SID and DID. */
#define UDS_SUB_HEADER_SIZE (2U) /* SID and sub-function. */

/**
 * Standard negative response codes. The basic lab keeps the ECU silent on
 * errors, so they only appear in the log, as the reason for the silence.
 */
typedef enum {
    UDS_NRC_NONE = 0x00,
    UDS_NRC_SERVICE_NOT_SUPPORTED = 0x11,
    UDS_NRC_SUB_FUNCTION_NOT_SUPPORTED = 0x12,
    UDS_NRC_WRONG_LENGTH = 0x13,
    UDS_NRC_CONDITIONS_NOT_CORRECT = 0x22,
    UDS_NRC_SEQUENCE_ERROR = 0x24,
    UDS_NRC_OUT_OF_RANGE = 0x31,
    UDS_NRC_ACCESS_DENIED = 0x33,
    UDS_NRC_INVALID_KEY = 0x35,
    UDS_NRC_DELAY_NOT_EXPIRED = 0x37
} uds_nrc_t;

/** @brief Short English text, for the log. */
const char *uds_nrc_text(uds_nrc_t nrc);

/** @brief Lab rule: K[i] = (S[i] + 1) mod 256. Not a cryptographic algorithm. */
void uds_key_from_seed(const uint8_t seed[UDS_SEED_SIZE], uint8_t key[UDS_SEED_SIZE]);

/** @brief Read a 16-bit value sent high byte first. */
uint16_t uds_get_u16(const uint8_t *bytes);

/** @brief Store a 16-bit value high byte first. */
void uds_put_u16(uint8_t *bytes, uint16_t value);

#endif /* UDS_H */
