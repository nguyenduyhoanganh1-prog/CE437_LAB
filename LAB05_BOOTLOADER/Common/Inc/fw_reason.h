/* Why something was refused, rolled back or ended. Stored in the metadata.
 *
 * The numbers are written to the Flash, so new values are added at the end only. */
#ifndef FW_REASON_H
#define FW_REASON_H

typedef enum {
    FW_REASON_NONE = 0,
    /* Boot manager. */
    FW_REASON_FIRST_BOOT,
    FW_REASON_META_RECOVERED,
    FW_REASON_UPDATE_INTERRUPTED,
    FW_REASON_SELFTEST_FAIL,
    FW_REASON_NOT_CONFIRMED,
    FW_REASON_CANDIDATE_INVALID,
    FW_REASON_ACTIVE_INVALID,
    /* Update manager. */
    FW_REASON_ABORTED,
    FW_REASON_TIMEOUT,
    FW_REASON_STATE,
    FW_REASON_SIZE,
    FW_REASON_DOWNGRADE,
    FW_REASON_SEQUENCE,
    FW_REASON_OFFSET,
    FW_REASON_LENGTH,
    FW_REASON_INCOMPLETE,
    FW_REASON_TOKEN,
    FW_REASON_FLASH,
    /* Image check. */
    FW_REASON_HEADER,
    FW_REASON_CRC,
    FW_REASON_VECTOR,
    FW_REASON_SIGNATURE,
    FW_REASON_COUNT
} fw_reason_t;

/* Text for the log. */
const char *fw_reason_name(fw_reason_t reason);

#endif /* FW_REASON_H */
