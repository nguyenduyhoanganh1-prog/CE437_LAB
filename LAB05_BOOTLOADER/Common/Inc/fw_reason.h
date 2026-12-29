/**
 * @file  fw_reason.h
 * @brief Why something was refused, rolled back or ended. Stored in the metadata.
 *
 * The numbers are written to the Flash, so new values are added at the end only.
 */
#ifndef FW_REASON_H
#define FW_REASON_H

typedef enum {
    FW_REASON_NONE = 0,
    /* Boot manager. */
    FW_REASON_FIRST_BOOT,        /**< No metadata yet, one valid image. */
    FW_REASON_META_RECOVERED,    /**< Metadata lost, rebuilt from the images. */
    FW_REASON_UPDATE_INTERRUPTED,/**< Reset while an image was being received. */
    FW_REASON_SELFTEST_FAIL,
    FW_REASON_NOT_CONFIRMED,     /**< Too many starts without CONFIRM. */
    FW_REASON_CANDIDATE_INVALID,
    FW_REASON_ACTIVE_INVALID,
    /* Update manager. */
    FW_REASON_ABORTED,
    FW_REASON_TIMEOUT,
    FW_REASON_STATE,             /**< Command not allowed in this state. */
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
    FW_REASON_VECTOR,            /**< Stack pointer or reset handler out of range. */
    FW_REASON_SIGNATURE,
    FW_REASON_COUNT
} fw_reason_t;

/** @brief Text for the log. */
const char *fw_reason_name(fw_reason_t reason);

#endif /* FW_REASON_H */
