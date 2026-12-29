/* Connects both CAN controllers with one CanTp instance each.
 *
 * Plays the role of CanIf and PduR: checks received frames, hands them to
 * CanTp, sends what CanTp produces, and passes complete messages upwards.
 * It also writes the [CANx-TX] and [CANx-RX] log lines. */
#ifndef DIAG_LINK_H
#define DIAG_LINK_H

#include <stddef.h>
#include <stdint.h>

#include "app_error.h"
#include "can_port.h"
#include "can_tp.h"

/* Told about every CanTp event of one node. May call diag_link_send(). */
typedef void (*diag_link_handler_t)(const can_tp_event_t *event, uint32_t now_ms);

/* Deliberate fault in the next Consecutive Frame of the Tester, for test T8. */
typedef enum {
    DIAG_LINK_FAULT_NONE = 0,
    DIAG_LINK_FAULT_WRONG_SN,
    DIAG_LINK_FAULT_DROP_CF
} diag_link_fault_t;

typedef struct {
    uint32_t rejected;
    uint32_t tp_errors;
    uint32_t link_errors;
} diag_link_stats_t;

typedef enum {
    DIAG_LINK_TP_NONE = 0,
    DIAG_LINK_TP_RUNNING,
    DIAG_LINK_TP_DONE,
    DIAG_LINK_TP_FAILED
} diag_link_tp_state_t;

typedef struct {
    diag_link_tp_state_t state;
    uint16_t done;
    uint16_t length;
} diag_link_progress_t;

/* Prepare both connections. Call after can_port_init(). */
app_error_t diag_link_init(diag_link_handler_t tester, diag_link_handler_t ecu);

/* Send one UDS message from the given node. It is copied. */
app_error_t diag_link_send(can_port_node_t node, const uint8_t *pdu, size_t length,
                           uint32_t now_ms);

/* Handle received frames, due frames and timeouts. Call in every loop. */
void diag_link_process(uint32_t now_ms);

/* Arm a fault; it is used once, by the next matching frame. */
void diag_link_inject(diag_link_fault_t fault);

/* Copy the counters of one node. */
app_error_t diag_link_get_stats(can_port_node_t node, diag_link_stats_t *stats);

/* Last or current multi-frame request, for the display. */
diag_link_progress_t diag_link_get_progress(void);

#endif /* DIAG_LINK_H */
