/**
 * @file  ecu_app.h
 * @brief ECU side (CAN2): runs the UDS server and answers on the bus.
 */
#ifndef ECU_APP_H
#define ECU_APP_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "can_tp.h"
#include "diag_config.h"
#include "sec_access.h"

typedef struct {
    sec_state_t security;
    uint32_t lockout_left_ms;
    uint8_t config[DIAG_DID_CONFIG_SIZE]; /**< Current DID F002. */
    bool nrc_mode;                        /**< Refusals are answered with 7F. */
} ecu_app_status_t;

/**
 * @brief Power-on state of the ECU: locked.
 *
 * @return APP_OK or APP_ERR_PARAM.
 */
app_error_t ecu_app_init(void);

/** @brief CanTp events of CAN2, see diag_link_init(). */
void ecu_app_on_event(const can_tp_event_t *event, uint32_t now_ms);

/** @brief Watch the lockout. Call in every loop. */
void ecu_app_process(uint32_t now_ms);

/**
 * @brief Lock the ECU for the next demonstration. NOT a UDS service.
 *
 * A running lockout goes on.
 */
void ecu_app_lock(void);

/**
 * @brief Extension task: answer refused requests with 7F <SID> <NRC>.
 *
 * Off after reset, as the basic lab wants a silent ECU. A lab switch, NOT a
 * UDS service.
 */
void ecu_app_set_nrc_mode(bool on);

/** @brief Current state, for the display, the LED and the STATUS command. */
ecu_app_status_t ecu_app_get_status(uint32_t now_ms);

#endif /* ECU_APP_H */
