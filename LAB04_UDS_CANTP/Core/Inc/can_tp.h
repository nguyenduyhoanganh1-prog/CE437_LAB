/* CAN Transport Protocol (subset of ISO 15765-2). Pure logic, no HAL.
 *
 * A CAN frame carries 8 bytes, a UDS message may be longer. CanTp cuts a long
 * message into frames and puts it together again on the other side:
 *
 *   sender                         receiver
 *     | First Frame  10 09 ... ------> |   total length + first 6 bytes
 *     | <------ Flow Control 30 08 19  |   go on, 8 frames per block, 25 ms gap
 *     | Consecutive  21 ... ---------> |   7 bytes each, sequence number 1..15,0
 *
 * Messages of up to 7 bytes fit in one Single Frame and need no Flow Control.
 *
 * One can_tp_t is one end of the connection. It can receive and send at the
 * same time. All functions must be called from the main loop, never from an
 * interrupt, and with the same time source. */
#ifndef CAN_TP_H
#define CAN_TP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_error.h"
#include "can_frame.h"

#define CAN_TP_PDU_MAX (32U) /* The lab needs 9; some room for experiments. */
#define CAN_TP_PADDING (0x55U)
#define CAN_TP_SINGLE_MAX (7U) /* Longest message in a Single Frame. */

typedef enum {
    CAN_TP_ERR_NONE = 0,
    CAN_TP_ERR_NOT_SENT,
    CAN_TP_ERR_LINK,
    CAN_TP_ERR_NO_FC,
    CAN_TP_ERR_NO_CF,
    CAN_TP_ERR_WRONG_SN,
    CAN_TP_ERR_FC_WAIT,
    CAN_TP_ERR_FC_OVERFLOW,
    CAN_TP_ERR_FC_INVALID,
    CAN_TP_ERR_TOO_LONG,
    CAN_TP_ERR_INTERRUPTED,
    CAN_TP_ERR_BAD_FRAME,
    CAN_TP_ERR_UNEXPECTED
} can_tp_error_t;

typedef enum {
    CAN_TP_EVENT_RX_SINGLE = 0,
    CAN_TP_EVENT_RX_FIRST,
    CAN_TP_EVENT_RX_SEGMENT,
    CAN_TP_EVENT_RX_COMPLETE,
    CAN_TP_EVENT_RX_ERROR,
    CAN_TP_EVENT_FC_SENT,
    CAN_TP_EVENT_FC_RECEIVED,
    CAN_TP_EVENT_TX_DONE,
    CAN_TP_EVENT_TX_ERROR,
    CAN_TP_EVENT_IGNORED
} can_tp_event_kind_t;

/* Only the fields that make sense for the kind are set; the others are zero. */
typedef struct {
    can_tp_event_kind_t kind;
    can_tp_error_t error;
    const uint8_t *pdu;
    uint16_t length;
    uint16_t done;
    uint8_t sn;
    uint8_t expected_sn;
    uint8_t flow_status;
    uint8_t block_size;
    uint8_t st_min;
} can_tp_event_t;

/* Hand one 8-byte frame to the driver. Must not block.
 *
 * Any result other than APP_OK makes CanTp try again until the timeout. */
typedef app_error_t (*can_tp_send_fn)(void *context, const uint8_t data[CAN_FRAME_DLC_MAX]);

/* Told about everything that happens. May call can_tp_send(). */
typedef void (*can_tp_notify_fn)(void *context, const can_tp_event_t *event);

typedef struct {
    can_tp_send_fn send;
    can_tp_notify_fn notify;
    void *context;
    uint8_t block_size;
    uint8_t st_min_ms;
    uint32_t timeout_ms;
} can_tp_config_t;

typedef enum { CAN_TP_RX_IDLE = 0, CAN_TP_RX_SEND_FC, CAN_TP_RX_WAIT_CF } can_tp_rx_state_t;

typedef enum {
    CAN_TP_TX_IDLE = 0,
    CAN_TP_TX_FIRST,
    CAN_TP_TX_WAIT_FC,
    CAN_TP_TX_GAP,
    CAN_TP_TX_SEGMENT
} can_tp_tx_state_t;

/* Do not access the fields directly. */
typedef struct {
    can_tp_config_t config;
    struct {
        can_tp_rx_state_t state;
        uint8_t pdu[CAN_TP_PDU_MAX];
        uint16_t length;
        uint16_t done;
        uint8_t next_sn;
        uint8_t block_left;
        uint8_t flow_status; /* To be sent in CAN_TP_RX_SEND_FC. */
        uint32_t since_ms;
    } rx;
    struct {
        can_tp_tx_state_t state;
        uint8_t pdu[CAN_TP_PDU_MAX];
        uint16_t length;
        uint16_t done;
        uint8_t next_sn;
        uint8_t block_size; /* From the receiver, 0 = no limit. */
        uint8_t block_left;
        uint32_t st_min_ms;
        uint32_t since_ms;
    } tx;
} can_tp_t;

/* Prepare one end of a connection. */
app_error_t can_tp_init(can_tp_t *tp, const can_tp_config_t *config);

/* Start sending a message. It is copied; can_tp_process() sends it. */
app_error_t can_tp_send(can_tp_t *tp, const uint8_t *pdu, size_t length, uint32_t now_ms);

/* Handle one received frame whose identifier belongs to this connection. */
void can_tp_receive(can_tp_t *tp, const uint8_t *data, uint8_t dlc, uint32_t now_ms);

/* Send what is due and check the timeouts. Call in every loop. */
void can_tp_process(can_tp_t *tp, uint32_t now_ms);

/* Cancel both directions because the bus does not work.
 *
 * Always reports CAN_TP_EVENT_TX_ERROR, because the frame that failed may have
 * been the last one of a message that already counted as sent. */
void can_tp_link_failed(can_tp_t *tp);

/* Short English text, for the log. */
const char *can_tp_error_text(can_tp_error_t error);

#endif /* CAN_TP_H */
