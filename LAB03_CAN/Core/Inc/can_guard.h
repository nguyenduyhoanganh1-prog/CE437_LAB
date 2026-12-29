/* Bounded bus-off recovery for both CAN nodes.
 *
 * A node that is bus-off (or failed to start) is restarted after 100 ms, then
 * 200, 400, 800 and 1600 ms. After five attempts without three stable seconds
 * the guard gives up, so a permanent fault never causes an endless restart loop.
 *
 * An attempt may block the main loop (see can_port_recover()), typically about
 * 11 ms when the bus is stuck dominant, so the other node can miss a send time.
 * This happens only while a node is faulty, and at most five times in a row. */
#ifndef CAN_GUARD_H
#define CAN_GUARD_H

#include <stdint.h>

#include "app_error.h"
#include "can_port.h"

#define CAN_GUARD_MAX_ATTEMPTS   (5U)
#define CAN_GUARD_FIRST_DELAY_MS (100U) /* Doubles with every attempt. */
#define CAN_GUARD_STABLE_MS      (3000U)

typedef enum {
    CAN_GUARD_OK = 0,
    CAN_GUARD_WAITING,
    CAN_GUARD_GAVE_UP
} can_guard_state_t;

typedef struct {
    can_guard_state_t state;
    uint32_t attempts;
    uint32_t recoveries;
} can_guard_status_t;

/* Reset the guard. Call after can_port_init(). */
void can_guard_init(uint32_t now_ms);

/* Check both nodes. Call from the main loop. */
void can_guard_process(uint32_t now_ms);

/* Start a new series of attempts, also after giving up. */
void can_guard_restart(void);

/* Copy the status of one node. */
app_error_t can_guard_get_status(can_port_node_t node, can_guard_status_t *status);

#endif /* CAN_GUARD_H */
