/* Tester side of UDS: one request, one response, one timeout. Pure logic. */
#ifndef UDS_CLIENT_H
#define UDS_CLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_error.h"

/* Enough of the request to recognise its response: SID, DID or sub-function. */
#define UDS_CLIENT_HEADER_MAX (3U)

typedef enum {
    UDS_CLIENT_POSITIVE = 0,
    UDS_CLIENT_NEGATIVE,
    UDS_CLIENT_FOREIGN,
    UDS_CLIENT_UNEXPECTED
} uds_client_match_t;

typedef enum { UDS_CLIENT_IDLE = 0, UDS_CLIENT_SENDING, UDS_CLIENT_WAITING } uds_client_state_t;

/* Zero-initialize before first use. Do not write the fields directly. */
typedef struct {
    uds_client_state_t state;
    uint8_t header[UDS_CLIENT_HEADER_MAX];
    uint8_t header_size;
    uint32_t start_ms;
    uint32_t sent_ms;
} uds_client_t;

/* Open a request. */
app_error_t uds_client_start(uds_client_t *client, const uint8_t *request, size_t length,
                             uint32_t now_ms);

/* The whole request is sent: the 150 ms response timeout starts now. */
void uds_client_sent(uds_client_t *client, uint32_t now_ms);

/* Compare a received message with the open request. */
uds_client_match_t uds_client_receive(uds_client_t *client, const uint8_t *response,
                                      size_t length);

/* True once when the response did not come in time; closes the request. */
bool uds_client_timed_out(uds_client_t *client, uint32_t now_ms);

/* Close the request, for example after a transport error. */
void uds_client_cancel(uds_client_t *client);

#endif /* UDS_CLIENT_H */
