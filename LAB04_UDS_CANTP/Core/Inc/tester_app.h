/**
 * @file  tester_app.h
 * @brief Tester side (CAN1): turns commands into UDS requests.
 *
 * One transaction at a time. Everything goes over the bus; this module never
 * calls the ECU directly.
 */
#ifndef TESTER_APP_H
#define TESTER_APP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_error.h"
#include "can_tp.h"
#include "diag_config.h"
#include "did_adc.h"

/**
 * @brief Reset the Tester.
 *
 * @param auto_read Read F001 once per second from the start.
 * @return APP_OK or APP_ERR_PARAM.
 */
app_error_t tester_app_init(bool auto_read, uint32_t now_ms);

/** @brief CanTp events of CAN1, see diag_link_init(). */
void tester_app_on_event(const can_tp_event_t *event, uint32_t now_ms);

/**
 * @brief Check the response timeout and start the periodic read.
 *
 * @param hold_auto True while a command is being typed, to keep the line readable.
 */
void tester_app_process(uint32_t now_ms, bool hold_auto);

/** @brief True until the response, the timeout or an error ended the transaction. */
bool tester_app_is_busy(void);

/** @brief Switch the periodic read of F001. */
void tester_app_set_auto(bool on, uint32_t now_ms);

/** @brief True while the periodic read is on. */
bool tester_app_is_auto(void);

/**
 * @brief Result of the last READ F001, for the display.
 *
 * @return APP_OK, APP_ERR_PARAM, or APP_ERR_EMPTY if there was no read yet or
 *         the last one failed.
 */
app_error_t tester_app_get_adc(did_adc_t *value);

/* The functions below start a transaction. The result shows up in the log.
 * They return APP_OK, APP_ERR_BUSY or APP_ERR_PARAM. */

/** @brief Service 0x22. Any DID is sent, also one the ECU does not know. */
app_error_t tester_app_read(uint16_t did, uint32_t now_ms);

/** @brief Service 0x2E, DID F002. */
app_error_t tester_app_write(const uint8_t data[DIAG_DID_CONFIG_SIZE], uint32_t now_ms);

/** @brief Service 0x27: seed, then key. @p bad_key sends one wrong byte. */
app_error_t tester_app_unlock(bool bad_key, uint32_t now_ms);

/** @brief Send any bytes, for tests with malformed requests. */
app_error_t tester_app_raw(const uint8_t *pdu, size_t length, uint32_t now_ms);

#endif /* TESTER_APP_H */
