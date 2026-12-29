/**
 * @file  diag_link.h
 * @brief Connects both CAN controllers with one CanTp instance each.
 *
 * Plays the role of CanIf and PduR: checks received frames, hands them to
 * CanTp, sends what CanTp produces, and passes complete messages upwards.
 * It also writes the [CANx-TX] and [CANx-RX] log lines.
 */
#ifndef DIAG_LINK_H
#define DIAG_LINK_H

#include <stddef.h>
#include <stdint.h>

#include "app_error.h"
#include "can_port.h"
#include "can_tp.h"

/** @brief Told about every CanTp event of one node. May call diag_link_send(). */
typedef void (*diag_link_handler_t)(const can_tp_event_t *event, uint32_t now_ms);

/** Deliberate fault in the next Consecutive Frame of the Tester, for test T8. */
typedef enum {
    DIAG_LINK_FAULT_NONE = 0,
    DIAG_LINK_FAULT_WRONG_SN, /**< Sequence number one too high. */
    DIAG_LINK_FAULT_DROP_CF   /**< Frame is not sent at all. */
} diag_link_fault_t;

typedef struct {
    uint32_t rejected;    /**< Frames with a wrong ID, type, DLC or PCI. */
    uint32_t tp_errors;   /**< Cancelled transmissions and receptions. */
    uint32_t link_errors; /**< Frames given up because nobody acknowledged. */
} diag_link_stats_t;

typedef enum {
    DIAG_LINK_TP_NONE = 0, /**< No multi-frame message since the start. */
    DIAG_LINK_TP_RUNNING,
    DIAG_LINK_TP_DONE,
    DIAG_LINK_TP_FAILED
} diag_link_tp_state_t;

typedef struct {
    diag_link_tp_state_t state;
    uint16_t done;   /**< Bytes that arrived at the ECU. */
    uint16_t length; /**< Length of the whole message. */
} diag_link_progress_t;

/**
 * @brief Prepare both connections. Call after can_port_init().
 *
 * @return APP_OK or APP_ERR_PARAM.
 */
app_error_t diag_link_init(diag_link_handler_t tester, diag_link_handler_t ecu);

/**
 * @brief Send one UDS message from the given node. It is copied.
 *
 * @return APP_OK, APP_ERR_BUSY or APP_ERR_PARAM.
 */
app_error_t diag_link_send(can_port_node_t node, const uint8_t *pdu, size_t length,
                           uint32_t now_ms);

/** @brief Handle received frames, due frames and timeouts. Call in every loop. */
void diag_link_process(uint32_t now_ms);

/** @brief Arm a fault; it is used once, by the next matching frame. */
void diag_link_inject(diag_link_fault_t fault);

/**
 * @brief Copy the counters of one node.
 *
 * @return APP_OK or APP_ERR_PARAM.
 */
app_error_t diag_link_get_stats(can_port_node_t node, diag_link_stats_t *stats);

/** @brief Last or current multi-frame request, for the display. */
diag_link_progress_t diag_link_get_progress(void);

#endif /* DIAG_LINK_H */
