/**
 * @file  uds_server.h
 * @brief UDS dispatcher of the ECU: services 0x22, 0x27 and 0x2E. Pure logic.
 *
 * Works on complete messages and knows nothing about CAN frames.
 */
#ifndef UDS_SERVER_H
#define UDS_SERVER_H

#include <stddef.h>
#include <stdint.h>

#include "app_error.h"
#include "diag_config.h"
#include "sec_access.h"
#include "uds.h"

#define UDS_SERVER_RESPONSE_MAX (8U)

/** @brief Supplies the current 12-bit ADC value. */
typedef app_error_t (*uds_server_read_adc_fn)(uint16_t *raw);

/** Do not write the fields directly. */
typedef struct {
    sec_access_t security;
    uint8_t config[DIAG_DID_CONFIG_SIZE]; /* DID F002, RAM only. */
    uds_server_read_adc_fn read_adc;
} uds_server_t;

typedef struct {
    uds_nrc_t nrc;  /**< UDS_NRC_NONE, or why there is no positive response. */
    uint16_t length; /**< Bytes in data; 0 when the request was refused. */
    uint8_t data[UDS_SERVER_RESPONSE_MAX];
} uds_server_response_t;

/**
 * @brief Power-on state: locked, F002 = 01 02 03 04 05 06.
 *
 * The start value differs from all test patterns, so a refused write is easy to
 * see in the log.
 *
 * @return APP_OK or APP_ERR_PARAM.
 */
app_error_t uds_server_init(uds_server_t *server, uds_server_read_adc_fn read_adc);

/**
 * @brief Execute one complete request.
 *
 * @param entropy Any changing value; used for the seed only.
 */
uds_server_response_t uds_server_handle(uds_server_t *server, const uint8_t *request,
                                        size_t length, uint32_t entropy, uint32_t now_ms);

/**
 * @brief Negative response 7F <sid> <nrc> (extension task, ISO 14229-1).
 *
 * The basic lab never sends it; ecu_app sends it only in NRC mode.
 */
uds_server_response_t uds_server_negative(uint8_t sid, uds_nrc_t nrc);

#endif /* UDS_SERVER_H */
