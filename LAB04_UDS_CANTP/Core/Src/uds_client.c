/**
 * @file  uds_client.c
 * @brief Tester side of UDS: one request, one response, one timeout.
 */
#include "uds_client.h"

#include <string.h>

#include "diag_config.h"
#include "uds.h"

#define NEGATIVE_SIZE       (3U) /* 7F, SID, NRC. */
#define NEGATIVE_SID_OFFSET (1U)

/* Bytes that a positive response repeats: the DID, or the sub-function. */
static uint8_t echoed_header_size(uint8_t sid, size_t length)
{
    size_t size = 1U;

    if ((sid == UDS_SID_READ_DID) || (sid == UDS_SID_WRITE_DID)) {
        size = UDS_DID_HEADER_SIZE;
    } else if (sid == UDS_SID_SECURITY_ACCESS) {
        size = UDS_SUB_HEADER_SIZE;
    } else {
        /* Unknown service: compare the SID only. */
    }
    return (uint8_t)((size < length) ? size : length);
}

app_error_t uds_client_start(uds_client_t *client, const uint8_t *request, size_t length,
                             uint32_t now_ms)
{
    if ((client == NULL) || (request == NULL) || (length == 0U)) {
        return APP_ERR_PARAM;
    }
    if (client->state != UDS_CLIENT_IDLE) {
        return APP_ERR_BUSY;
    }

    client->header_size = echoed_header_size(request[0], length);
    (void)memcpy(client->header, request, client->header_size);
    client->start_ms = now_ms;
    client->state = UDS_CLIENT_SENDING;
    return APP_OK;
}

void uds_client_sent(uds_client_t *client, uint32_t now_ms)
{
    if (client->state == UDS_CLIENT_SENDING) {
        client->sent_ms = now_ms;
        client->state = UDS_CLIENT_WAITING;
    }
}

uds_client_match_t uds_client_receive(uds_client_t *client, const uint8_t *response, size_t length)
{
    if (client->state == UDS_CLIENT_IDLE) {
        return UDS_CLIENT_UNEXPECTED;
    }
    if (client->state == UDS_CLIENT_SENDING) {
        return UDS_CLIENT_FOREIGN; /* A late answer to an earlier request. */
    }
    if ((length == NEGATIVE_SIZE) && (response[0] == UDS_SID_NEGATIVE) &&
        (response[NEGATIVE_SID_OFFSET] == client->header[0])) {
        client->state = UDS_CLIENT_IDLE;
        return UDS_CLIENT_NEGATIVE;
    }
    if ((length < client->header_size) ||
        (response[0] != (uint8_t)(client->header[0] + UDS_POSITIVE_OFFSET)) ||
        (memcmp(&response[1], &client->header[1], (size_t)client->header_size - 1U) != 0)) {
        return UDS_CLIENT_FOREIGN;
    }
    client->state = UDS_CLIENT_IDLE;
    return UDS_CLIENT_POSITIVE;
}

bool uds_client_timed_out(uds_client_t *client, uint32_t now_ms)
{
    if ((client->state != UDS_CLIENT_WAITING) ||
        ((uint32_t)(now_ms - client->sent_ms) < DIAG_RESPONSE_TIMEOUT_MS)) {
        return false;
    }
    client->state = UDS_CLIENT_IDLE;
    return true;
}

void uds_client_cancel(uds_client_t *client)
{
    client->state = UDS_CLIENT_IDLE;
}
