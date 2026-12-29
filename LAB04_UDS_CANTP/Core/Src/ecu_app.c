/**
 * @file  ecu_app.c
 * @brief ECU side (CAN2): runs the UDS server and answers on the bus.
 */
#include "ecu_app.h"

#include <stdbool.h>
#include <string.h>

#include "adc_port.h"
#include "diag_link.h"
#include "diag_log.h"
#include "dwt_clock.h"
#include "uds_server.h"

static uds_server_t s_server;
static bool s_lockout_seen; /* The end of this lockout still has to be logged. */
static bool s_nrc_mode;     /* Extension: send 7F instead of staying silent. */

static void log_state_change(sec_state_t before)
{
    if (before != s_server.security.state) {
        diag_log("SEC", "%s -> %s", sec_access_state_text(before),
                 sec_access_state_text(s_server.security.state));
    }
}

static void log_refusal(const can_tp_event_t *request, uds_nrc_t nrc, uint32_t now_ms)
{
    const uint32_t lockout_left_ms = sec_access_lockout_left(&s_server.security, now_ms);

    /* In NRC mode the outcome of sending 7F is logged once it is known. */
    diag_log("ECU", "SID=%02X refused: %s (NRC %02X%s)", (unsigned int)request->pdu[0],
             uds_nrc_text(nrc), (unsigned int)nrc, s_nrc_mode ? "" : ", not sent");
    if (lockout_left_ms > 0U) {
        diag_log("SEC", "lockout, %lu ms left", (unsigned long)lockout_left_ms);
    }
}

/* Shows that F002 changed completely, or not at all. */
static void log_config(const char *what)
{
    char hex[DIAG_LOG_HEX_SIZE(DIAG_DID_CONFIG_SIZE)];

    diag_log("ECU", "F002 %s = %s (ECU %s)", what,
             diag_log_hex(hex, sizeof(hex), s_server.config, sizeof(s_server.config)),
             sec_access_state_text(s_server.security.state));
}

static bool send(const uds_server_response_t *response, uint32_t now_ms)
{
    if (diag_link_send(CAN_PORT_NODE2, response->data, response->length, now_ms) != APP_OK) {
        diag_log("ECU", "response lost, previous one still being sent");
        return false;
    }
    return true;
}

/* Extension task: answer a refused request with 7F <SID> <NRC>. */
static void send_negative(uint8_t sid, uds_nrc_t nrc, uint32_t now_ms)
{
    const uds_server_response_t negative = uds_server_negative(sid, nrc);

    if (send(&negative, now_ms)) {
        diag_log("ECU", "negative response 7F %02X %02X sent", (unsigned int)sid,
                 (unsigned int)nrc);
    }
}

static void execute(const can_tp_event_t *request, uint32_t now_ms)
{
    const sec_state_t before = s_server.security.state;
    const bool is_write = (request->pdu[0] == UDS_SID_WRITE_DID);
    const uds_server_response_t response = uds_server_handle(
        &s_server, request->pdu, request->length, dwt_clock_cycles(), now_ms);

    log_state_change(before);
    if (response.nrc != UDS_NRC_NONE) {
        log_refusal(request, response.nrc, now_ms);
        if (is_write) {
            log_config("unchanged");
        }
        if (s_nrc_mode) {
            send_negative(request->pdu[0], response.nrc, now_ms);
        }
        return;
    }
    if (is_write) {
        log_config("committed");
    }
    (void)send(&response, now_ms); /* A failure is logged inside. */
}

app_error_t ecu_app_init(void)
{
    s_lockout_seen = false;
    s_nrc_mode = false;
    return uds_server_init(&s_server, adc_port_read);
}

void ecu_app_on_event(const can_tp_event_t *event, uint32_t now_ms)
{
    switch (event->kind) {
    case CAN_TP_EVENT_RX_SINGLE:
    case CAN_TP_EVENT_RX_COMPLETE:
        execute(event, now_ms);
        break;
    case CAN_TP_EVENT_RX_ERROR:
        log_config("unchanged"); /* The part that did arrive never got this far. */
        break;
    default:
        break; /* diag_link logs the transport details. */
    }
}

void ecu_app_process(uint32_t now_ms)
{
    sec_access_process(&s_server.security, now_ms);
    if (s_lockout_seen && !s_server.security.lockout) {
        diag_log("SEC", "lockout over, a new seed may be requested");
    }
    s_lockout_seen = s_server.security.lockout;
}

void ecu_app_lock(void)
{
    const sec_state_t before = s_server.security.state;

    sec_access_lock(&s_server.security);
    log_state_change(before);
}

void ecu_app_set_nrc_mode(bool on)
{
    s_nrc_mode = on;
}

ecu_app_status_t ecu_app_get_status(uint32_t now_ms)
{
    ecu_app_status_t status = {
        .security = s_server.security.state,
        .lockout_left_ms = sec_access_lockout_left(&s_server.security, now_ms),
        .nrc_mode = s_nrc_mode,
    };

    (void)memcpy(status.config, s_server.config, sizeof(status.config));
    return status;
}
