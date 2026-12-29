/**
 * @file  tester_app.c
 * @brief Tester side (CAN1): turns commands into UDS requests.
 */
#include "tester_app.h"

#include <string.h>

#include "app_timing.h"
#include "did_adc.h"
#include "diag_link.h"
#include "diag_log.h"
#include "uds.h"
#include "uds_client.h"

#define NRC_OFFSET (2U)

typedef enum { OP_READ = 0, OP_WRITE, OP_SEED, OP_KEY, OP_RAW } operation_t;

typedef struct {
    uds_client_t client;
    operation_t operation;
    uint16_t did; /* OP_READ and OP_WRITE. */
    bool bad_key;
    bool auto_read;
    periodic_t auto_timer;
    did_adc_t adc;
    bool adc_valid;
} tester_t;

static tester_t s_tester;

static const char *operation_name(operation_t operation)
{
    static const char *const names[] = {
        [OP_READ] = "READ", [OP_WRITE] = "WRITE", [OP_SEED] = "REQUEST SEED",
        [OP_KEY] = "SEND KEY", [OP_RAW] = "RAW",
    };

    return names[operation];
}

/* ---------- Requests ---------- */

static app_error_t start(operation_t operation, const uint8_t *pdu, size_t length, uint32_t now_ms)
{
    char hex[DIAG_LOG_HEX_SIZE(CAN_TP_PDU_MAX)];
    app_error_t result;

    if (length > CAN_TP_PDU_MAX) {
        return APP_ERR_PARAM;
    }
    result = uds_client_start(&s_tester.client, pdu, length, now_ms);
    if (result != APP_OK) {
        return result;
    }
    result = diag_link_send(CAN_PORT_NODE1, pdu, length, now_ms);
    if (result != APP_OK) {
        uds_client_cancel(&s_tester.client);
        return result;
    }

    s_tester.operation = operation;
    diag_log_detail("REQ", "%s | UDS=%s", operation_name(operation),
                    diag_log_hex(hex, sizeof(hex), pdu, length));
    return APP_OK;
}

static app_error_t start_read(uint16_t did, uint32_t now_ms)
{
    uint8_t pdu[UDS_DID_HEADER_SIZE] = {UDS_SID_READ_DID};

    uds_put_u16(&pdu[1], did);
    s_tester.did = did;
    return start(OP_READ, pdu, sizeof(pdu), now_ms);
}

app_error_t tester_app_read(uint16_t did, uint32_t now_ms)
{
    if (tester_app_is_busy()) {
        return APP_ERR_BUSY;
    }
    diag_log_set_detail(true);
    return start_read(did, now_ms);
}

app_error_t tester_app_write(const uint8_t data[DIAG_DID_CONFIG_SIZE], uint32_t now_ms)
{
    uint8_t pdu[UDS_DID_HEADER_SIZE + DIAG_DID_CONFIG_SIZE] = {UDS_SID_WRITE_DID};

    if (data == NULL) {
        return APP_ERR_PARAM;
    }
    if (tester_app_is_busy()) {
        return APP_ERR_BUSY;
    }
    uds_put_u16(&pdu[1], DIAG_DID_CONFIG);
    (void)memcpy(&pdu[UDS_DID_HEADER_SIZE], data, DIAG_DID_CONFIG_SIZE);
    s_tester.did = DIAG_DID_CONFIG;
    diag_log_set_detail(true);
    return start(OP_WRITE, pdu, sizeof(pdu), now_ms);
}

app_error_t tester_app_unlock(bool bad_key, uint32_t now_ms)
{
    const uint8_t pdu[UDS_SUB_HEADER_SIZE] = {UDS_SID_SECURITY_ACCESS, UDS_SUB_REQUEST_SEED};

    if (tester_app_is_busy()) {
        return APP_ERR_BUSY;
    }
    s_tester.bad_key = bad_key;
    diag_log_set_detail(true);
    return start(OP_SEED, pdu, sizeof(pdu), now_ms);
}

app_error_t tester_app_raw(const uint8_t *pdu, size_t length, uint32_t now_ms)
{
    if (tester_app_is_busy()) {
        return APP_ERR_BUSY;
    }
    diag_log_set_detail(true);
    return start(OP_RAW, pdu, length, now_ms);
}

/* Second half of SECURE: the key follows directly after the seed. */
static void send_key(const uint8_t seed[UDS_SEED_SIZE], uint32_t now_ms)
{
    uint8_t pdu[UDS_SUB_HEADER_SIZE + UDS_SEED_SIZE] = {UDS_SID_SECURITY_ACCESS, UDS_SUB_SEND_KEY};
    uint8_t *key = &pdu[UDS_SUB_HEADER_SIZE];
    char seed_hex[DIAG_LOG_HEX_SIZE(UDS_SEED_SIZE)];
    char key_hex[DIAG_LOG_HEX_SIZE(UDS_SEED_SIZE)];

    uds_key_from_seed(seed, key);
    if (s_tester.bad_key) {
        key[UDS_SEED_SIZE - 1U] = (uint8_t)(key[UDS_SEED_SIZE - 1U] + 1U);
    }
    diag_log("RSP", "seed=%s key=%s%s",
             diag_log_hex(seed_hex, sizeof(seed_hex), seed, UDS_SEED_SIZE),
             diag_log_hex(key_hex, sizeof(key_hex), key, UDS_SEED_SIZE),
             s_tester.bad_key ? " (last byte wrong on purpose)" : "");
    if (start(OP_KEY, pdu, sizeof(pdu), now_ms) != APP_OK) {
        diag_log("RSP", "SEND KEY could not be started");
    }
}

/* ---------- Responses ---------- */

/* An old value must not look like a current one after a failed read. */
static void forget_adc(void)
{
    if ((s_tester.operation == OP_READ) && (s_tester.did == DIAG_DID_ADC)) {
        s_tester.adc_valid = false;
    }
}

static void finish_read(const can_tp_event_t *response, unsigned long elapsed_ms)
{
    did_adc_t value;

    if ((s_tester.did != DIAG_DID_ADC) ||
        (response->length != (UDS_DID_HEADER_SIZE + DIAG_DID_ADC_SIZE)) ||
        (did_adc_decode(&response->pdu[UDS_DID_HEADER_SIZE], &value) != APP_OK)) {
        forget_adc();
        diag_log("RSP", "READ %04X invalid data record", (unsigned int)s_tester.did);
        return;
    }
    s_tester.adc = value;
    s_tester.adc_valid = true;
    diag_log("RSP", "F001 raw=%u mV=%u state=%s t=%lums", (unsigned int)value.raw,
             (unsigned int)value.millivolts, did_adc_level_text(value.level), elapsed_ms);
}

static void finish_positive(const can_tp_event_t *response, uint32_t now_ms)
{
    const unsigned long elapsed_ms =
        (unsigned long)(uint32_t)(now_ms - s_tester.client.start_ms);
    char hex[DIAG_LOG_HEX_SIZE(CAN_TP_PDU_MAX)];

    switch (s_tester.operation) {
    case OP_READ:
        finish_read(response, elapsed_ms);
        break;
    case OP_WRITE:
        diag_log("RSP", "WRITE F002 accepted t=%lums", elapsed_ms);
        break;
    case OP_SEED:
        if (response->length == (UDS_SUB_HEADER_SIZE + UDS_SEED_SIZE)) {
            send_key(&response->pdu[UDS_SUB_HEADER_SIZE], now_ms);
        } else {
            diag_log("RSP", "seed has a wrong length");
        }
        break;
    case OP_KEY:
        diag_log("RSP", "key accepted t=%lums", elapsed_ms);
        break;
    case OP_RAW:
    default:
        diag_log("RSP", "%s t=%lums",
                 diag_log_hex(hex, sizeof(hex), response->pdu, response->length), elapsed_ms);
        break;
    }
}

static void receive(const can_tp_event_t *response, uint32_t now_ms)
{
    char hex[DIAG_LOG_HEX_SIZE(CAN_TP_PDU_MAX)];

    switch (uds_client_receive(&s_tester.client, response->pdu, response->length)) {
    case UDS_CLIENT_POSITIVE:
        finish_positive(response, now_ms);
        break;
    case UDS_CLIENT_NEGATIVE:
        forget_adc();
        diag_log("RSP", "%s negative response: NRC %02X %s t=%lums",
                 operation_name(s_tester.operation), (unsigned int)response->pdu[NRC_OFFSET],
                 uds_nrc_text((uds_nrc_t)response->pdu[NRC_OFFSET]),
                 (unsigned long)(uint32_t)(now_ms - s_tester.client.start_ms));
        break;
    case UDS_CLIENT_FOREIGN:
    case UDS_CLIENT_UNEXPECTED:
    default:
        diag_log("RSP", "ignored, does not belong to an open request: %s",
                 diag_log_hex(hex, sizeof(hex), response->pdu, response->length));
        break;
    }
}

void tester_app_on_event(const can_tp_event_t *event, uint32_t now_ms)
{
    switch (event->kind) {
    case CAN_TP_EVENT_RX_SINGLE:
    case CAN_TP_EVENT_RX_COMPLETE:
        receive(event, now_ms);
        break;
    case CAN_TP_EVENT_TX_DONE:
        uds_client_sent(&s_tester.client, now_ms);
        break;
    case CAN_TP_EVENT_TX_ERROR:
        if (tester_app_is_busy()) {
            uds_client_cancel(&s_tester.client);
            forget_adc();
            diag_log("RSP", "%s failed in the transport layer: %s",
                     operation_name(s_tester.operation), can_tp_error_text(event->error));
        }
        break;
    default:
        break; /* diag_link logs the transport details. */
    }
}

static void log_timeout(void)
{
    char hex[DIAG_LOG_HEX_SIZE(UDS_CLIENT_HEADER_MAX)];

    diag_log("RSP", "%s TIMEOUT: no answer to %s.. on id=%03X within %u ms",
             operation_name(s_tester.operation),
             diag_log_hex(hex, sizeof(hex), s_tester.client.header, s_tester.client.header_size),
             (unsigned int)DIAG_RESPONSE_ID, (unsigned int)DIAG_RESPONSE_TIMEOUT_MS);
}

/* ---------- Main loop ---------- */

app_error_t tester_app_init(bool auto_read, uint32_t now_ms)
{
    s_tester = (tester_t){.auto_read = auto_read};
    return periodic_init(&s_tester.auto_timer, DIAG_AUTO_READ_PERIOD_MS, now_ms);
}

void tester_app_process(uint32_t now_ms, bool hold_auto)
{
    if (uds_client_timed_out(&s_tester.client, now_ms)) {
        forget_adc();
        log_timeout();
    }

    /* A period that falls into another transaction is skipped, not queued. */
    if (periodic_is_due(&s_tester.auto_timer, now_ms) && s_tester.auto_read && !hold_auto &&
        !tester_app_is_busy()) {
        diag_log_set_detail(false); /* One result line per second is enough. */
        if (start_read(DIAG_DID_ADC, now_ms) != APP_OK) {
            diag_log("RSP", "periodic READ could not be started");
        }
    }
}

bool tester_app_is_busy(void)
{
    return s_tester.client.state != UDS_CLIENT_IDLE;
}

void tester_app_set_auto(bool on, uint32_t now_ms)
{
    s_tester.auto_read = on;
    (void)periodic_init(&s_tester.auto_timer, DIAG_AUTO_READ_PERIOD_MS, now_ms); /* Constants. */
}

bool tester_app_is_auto(void)
{
    return s_tester.auto_read;
}

app_error_t tester_app_get_adc(did_adc_t *value)
{
    if (value == NULL) {
        return APP_ERR_PARAM;
    }
    if (!s_tester.adc_valid) {
        return APP_ERR_EMPTY;
    }
    *value = s_tester.adc;
    return APP_OK;
}
