/**
 * @file  uds_client.h
 * @brief Tester side of UDS: one request, one response, one timeout. Pure logic.
 */
#ifndef UDS_CLIENT_H
#define UDS_CLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_error.h"

/** Enough of the request to recognise its response: SID, DID or sub-function. */
#define UDS_CLIENT_HEADER_MAX (3U)

typedef enum {
    UDS_CLIENT_POSITIVE = 0, /**< Answer to our request; the request is finished. */
    UDS_CLIENT_NEGATIVE,     /**< 7F with our SID; the request is finished. */
    UDS_CLIENT_FOREIGN,      /**< Does not belong to the request; keep waiting. */
    UDS_CLIENT_UNEXPECTED    /**< No request is open, for example a late answer. */
} uds_client_match_t;

typedef enum { UDS_CLIENT_IDLE = 0, UDS_CLIENT_SENDING, UDS_CLIENT_WAITING } uds_client_state_t;

/** Zero-initialize before first use. Do not write the fields directly. */
typedef struct {
    uds_client_state_t state;
    uint8_t header[UDS_CLIENT_HEADER_MAX];
    uint8_t header_size;
    uint32_t start_ms; /**< When the request was started. */
    uint32_t sent_ms;  /**< When its last frame was handed to the driver. */
} uds_client_t;

/**
 * @brief Open a request.
 *
 * @return APP_OK, APP_ERR_BUSY (one is open already) or APP_ERR_PARAM.
 */
app_error_t uds_client_start(uds_client_t *client, const uint8_t *request, size_t length,
                             uint32_t now_ms);

/** @brief The whole request is sent: the 150 ms response timeout starts now. */
void uds_client_sent(uds_client_t *client, uint32_t now_ms);

/** @brief Compare a received message with the open request. */
uds_client_match_t uds_client_receive(uds_client_t *client, const uint8_t *response,
                                      size_t length);

/** @brief True once when the response did not come in time; closes the request. */
bool uds_client_timed_out(uds_client_t *client, uint32_t now_ms);

/** @brief Close the request, for example after a transport error. */
void uds_client_cancel(uds_client_t *client);

#endif /* UDS_CLIENT_H */
