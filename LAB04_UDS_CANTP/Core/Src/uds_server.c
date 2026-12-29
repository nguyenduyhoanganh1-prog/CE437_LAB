/**
 * @file  uds_server.c
 * @brief UDS dispatcher of the ECU: services 0x22, 0x27 and 0x2E.
 */
#include "uds_server.h"

#include <string.h>

#include "did_adc.h"

#define DID_OFFSET    (1U)
#define SUB_OFFSET    (1U)
#define NEGATIVE_SIZE (3U) /* 7F, SID, NRC. */

_Static_assert((UDS_DID_HEADER_SIZE + DIAG_DID_ADC_SIZE) <= UDS_SERVER_RESPONSE_MAX,
               "F001 response does not fit");
_Static_assert((UDS_SUB_HEADER_SIZE + UDS_SEED_SIZE) <= UDS_SERVER_RESPONSE_MAX,
               "Seed response does not fit");
_Static_assert(NEGATIVE_SIZE <= UDS_SERVER_RESPONSE_MAX, "Negative response does not fit");

static uds_server_response_t refuse(uds_nrc_t nrc)
{
    return (uds_server_response_t){.nrc = nrc};
}

/* Positive response that starts like the request: SID + 0x40, then an echo. */
static uds_server_response_t accept(const uint8_t *request, uint16_t header_size)
{
    uds_server_response_t response = {.nrc = UDS_NRC_NONE, .length = header_size};

    (void)memcpy(response.data, request, header_size);
    response.data[0] = (uint8_t)(request[0] + UDS_POSITIVE_OFFSET);
    return response;
}

static uds_server_response_t read_did(const uds_server_t *server, const uint8_t *request,
                                      size_t length)
{
    uds_server_response_t response;
    did_adc_t value;
    uint16_t raw = 0U;

    if (length != UDS_DID_HEADER_SIZE) { /* Exactly one DID per request. */
        return refuse(UDS_NRC_WRONG_LENGTH);
    }
    if (uds_get_u16(&request[DID_OFFSET]) != DIAG_DID_ADC) {
        return refuse(UDS_NRC_OUT_OF_RANGE);
    }
    if (server->read_adc(&raw) != APP_OK) {
        return refuse(UDS_NRC_CONDITIONS_NOT_CORRECT);
    }

    value = did_adc_from_raw(raw);
    response = accept(request, UDS_DID_HEADER_SIZE);
    did_adc_encode(&value, &response.data[UDS_DID_HEADER_SIZE]);
    response.length = UDS_DID_HEADER_SIZE + DIAG_DID_ADC_SIZE;
    return response;
}

static uds_server_response_t write_did(uds_server_t *server, const uint8_t *request, size_t length)
{
    if (length < UDS_DID_HEADER_SIZE) {
        return refuse(UDS_NRC_WRONG_LENGTH);
    }
    if (uds_get_u16(&request[DID_OFFSET]) != DIAG_DID_CONFIG) {
        return refuse(UDS_NRC_OUT_OF_RANGE);
    }
    if (length != (UDS_DID_HEADER_SIZE + DIAG_DID_CONFIG_SIZE)) {
        return refuse(UDS_NRC_WRONG_LENGTH);
    }
    if (server->security.state != SEC_UNLOCKED) {
        return refuse(UDS_NRC_ACCESS_DENIED);
    }

    /* All checks passed: the six bytes change together or not at all. */
    (void)memcpy(server->config, &request[UDS_DID_HEADER_SIZE], sizeof(server->config));
    return accept(request, UDS_DID_HEADER_SIZE);
}

static uds_server_response_t request_seed(uds_server_t *server, const uint8_t *request,
                                          size_t length, uint32_t entropy, uint32_t now_ms)
{
    uds_server_response_t response = accept(request, UDS_SUB_HEADER_SIZE);
    uds_nrc_t nrc;

    if (length != UDS_SUB_HEADER_SIZE) {
        return refuse(UDS_NRC_WRONG_LENGTH);
    }
    nrc = sec_access_request_seed(&server->security, entropy, now_ms,
                                  &response.data[UDS_SUB_HEADER_SIZE]);
    if (nrc != UDS_NRC_NONE) {
        return refuse(nrc);
    }
    response.length = UDS_SUB_HEADER_SIZE + UDS_SEED_SIZE;
    return response;
}

static uds_server_response_t send_key(uds_server_t *server, const uint8_t *request, size_t length,
                                      uint32_t now_ms)
{
    uds_nrc_t nrc;

    if (length != (UDS_SUB_HEADER_SIZE + UDS_SEED_SIZE)) {
        return refuse(UDS_NRC_WRONG_LENGTH);
    }
    nrc = sec_access_send_key(&server->security, &request[UDS_SUB_HEADER_SIZE], now_ms);
    return (nrc == UDS_NRC_NONE) ? accept(request, UDS_SUB_HEADER_SIZE) : refuse(nrc);
}

static uds_server_response_t security_access(uds_server_t *server, const uint8_t *request,
                                             size_t length, uint32_t entropy, uint32_t now_ms)
{
    uds_server_response_t response;

    if (length < UDS_SUB_HEADER_SIZE) {
        return refuse(UDS_NRC_WRONG_LENGTH);
    }

    switch (request[SUB_OFFSET]) {
    case UDS_SUB_REQUEST_SEED:
        response = request_seed(server, request, length, entropy, now_ms);
        break;
    case UDS_SUB_SEND_KEY:
        response = send_key(server, request, length, now_ms);
        break;
    default:
        response = refuse(UDS_NRC_SUB_FUNCTION_NOT_SUPPORTED);
        break;
    }
    return response;
}

uds_server_response_t uds_server_negative(uint8_t sid, uds_nrc_t nrc)
{
    return (uds_server_response_t){
        .nrc = nrc,
        .length = NEGATIVE_SIZE,
        .data = {UDS_SID_NEGATIVE, sid, (uint8_t)nrc},
    };
}

app_error_t uds_server_init(uds_server_t *server, uds_server_read_adc_fn read_adc)
{
    static const uint8_t start_value[DIAG_DID_CONFIG_SIZE] = {1U, 2U, 3U, 4U, 5U, 6U};

    if ((server == NULL) || (read_adc == NULL)) {
        return APP_ERR_PARAM;
    }
    sec_access_init(&server->security);
    (void)memcpy(server->config, start_value, sizeof(server->config));
    server->read_adc = read_adc;
    return APP_OK;
}

uds_server_response_t uds_server_handle(uds_server_t *server, const uint8_t *request,
                                        size_t length, uint32_t entropy, uint32_t now_ms)
{
    uds_server_response_t response;

    if ((server == NULL) || (request == NULL) || (length == 0U)) {
        return refuse(UDS_NRC_WRONG_LENGTH);
    }

    switch (request[0]) {
    case UDS_SID_READ_DID:
        response = read_did(server, request, length);
        break;
    case UDS_SID_WRITE_DID:
        response = write_did(server, request, length);
        break;
    case UDS_SID_SECURITY_ACCESS:
        response = security_access(server, request, length, entropy, now_ms);
        break;
    default:
        response = refuse(UDS_NRC_SERVICE_NOT_SUPPORTED);
        break;
    }
    return response;
}
