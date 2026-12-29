/**
 * @file  fw_reason.c
 * @brief Texts of the reason codes.
 */
#include "fw_reason.h"

#include <stdint.h>

const char *fw_reason_name(fw_reason_t reason)
{
    static const char *const names[FW_REASON_COUNT] = {
        [FW_REASON_NONE] = "NONE",
        [FW_REASON_FIRST_BOOT] = "FIRST_BOOT",
        [FW_REASON_META_RECOVERED] = "META_RECOVERED",
        [FW_REASON_UPDATE_INTERRUPTED] = "UPDATE_INTERRUPTED",
        [FW_REASON_SELFTEST_FAIL] = "SELFTEST_FAIL",
        [FW_REASON_NOT_CONFIRMED] = "NOT_CONFIRMED",
        [FW_REASON_CANDIDATE_INVALID] = "CANDIDATE_INVALID",
        [FW_REASON_ACTIVE_INVALID] = "ACTIVE_INVALID",
        [FW_REASON_ABORTED] = "ABORTED",
        [FW_REASON_TIMEOUT] = "TIMEOUT",
        [FW_REASON_STATE] = "WRONG_STATE",
        [FW_REASON_SIZE] = "SIZE",
        [FW_REASON_DOWNGRADE] = "DOWNGRADE",
        [FW_REASON_SEQUENCE] = "SEQUENCE",
        [FW_REASON_OFFSET] = "OFFSET",
        [FW_REASON_LENGTH] = "LENGTH",
        [FW_REASON_INCOMPLETE] = "INCOMPLETE",
        [FW_REASON_TOKEN] = "TOKEN",
        [FW_REASON_FLASH] = "FLASH",
        [FW_REASON_HEADER] = "HEADER",
        [FW_REASON_CRC] = "CRC",
        [FW_REASON_VECTOR] = "VECTOR",
        [FW_REASON_SIGNATURE] = "SIGNATURE",
    };

    return ((uint32_t)reason < (uint32_t)FW_REASON_COUNT) ? names[reason] : "?";
}
