/**
 * @file  can_guard.c
 * @brief Bounded bus-off recovery for both CAN nodes.
 */
#include "can_guard.h"

#include <stdbool.h>
#include <stddef.h>

#include "app_timing.h"

#define CHECK_PERIOD_MS (10U)

typedef struct {
    can_guard_status_t status;
    uint32_t since_ms; /* Start of the current state or of the last attempt. */
} guard_t;

static guard_t s_guard[CAN_PORT_NODE_COUNT];
static periodic_t s_timer;

/* 100, 200, 400 ... ms. attempts never exceeds CAN_GUARD_MAX_ATTEMPTS. */
static uint32_t delay_ms(uint32_t attempts)
{
    return CAN_GUARD_FIRST_DELAY_MS << attempts;
}

static void enter(guard_t *guard, can_guard_state_t state, uint32_t now_ms)
{
    guard->status.state = state;
    guard->since_ms = now_ms;
}

static void update_ok(guard_t *guard, bool faulty, uint32_t now_ms)
{
    if (faulty) {
        enter(guard,
              (guard->status.attempts < CAN_GUARD_MAX_ATTEMPTS) ? CAN_GUARD_WAITING
                                                                : CAN_GUARD_GAVE_UP,
              now_ms);
    } else if ((uint32_t)(now_ms - guard->since_ms) >= CAN_GUARD_STABLE_MS) {
        guard->status.attempts = 0U; /* Stable again: the next fault is a new one. */
        guard->since_ms = now_ms;
    } else {
        /* Not stable for long enough yet. */
    }
}

static void update_waiting(guard_t *guard, can_port_node_t node, bool faulty, uint32_t now_ms)
{
    if (!faulty) {
        guard->status.recoveries++;
        enter(guard, CAN_GUARD_OK, now_ms);
    } else if ((uint32_t)(now_ms - guard->since_ms) < delay_ms(guard->status.attempts)) {
        /* Keep waiting. */
    } else if (guard->status.attempts >= CAN_GUARD_MAX_ATTEMPTS) {
        enter(guard, CAN_GUARD_GAVE_UP, now_ms);
    } else {
        guard->status.attempts++;
        guard->since_ms = now_ms;
        /* The result shows up in the node statistics at the next check. */
        (void)can_port_recover(node);
    }
}

static void update(can_port_node_t node, uint32_t now_ms)
{
    guard_t *guard = &s_guard[node];
    can_port_stats_t stats;
    bool faulty;

    if (can_port_get_stats(node, &stats) != APP_OK) {
        return;
    }
    faulty = (!stats.started || stats.bus_off);

    switch (guard->status.state) {
    case CAN_GUARD_WAITING:
        update_waiting(guard, node, faulty, now_ms);
        break;
    case CAN_GUARD_GAVE_UP:
        if (!faulty) {
            enter(guard, CAN_GUARD_OK, now_ms);
        }
        break;
    case CAN_GUARD_OK:
    default:
        update_ok(guard, faulty, now_ms);
        break;
    }
}

void can_guard_init(uint32_t now_ms)
{
    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        s_guard[i] = (guard_t){.since_ms = now_ms};
    }
    (void)periodic_init(&s_timer, CHECK_PERIOD_MS, now_ms); /* Constant arguments. */
}

void can_guard_process(uint32_t now_ms)
{
    if (!periodic_is_due(&s_timer, now_ms)) {
        return;
    }
    update(CAN_PORT_NODE1, now_ms);
    update(CAN_PORT_NODE2, now_ms);
}

void can_guard_restart(void)
{
    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        s_guard[i].status.attempts = 0U;
        if (s_guard[i].status.state == CAN_GUARD_GAVE_UP) {
            s_guard[i].status.state = CAN_GUARD_OK; /* Judged again at the next check. */
        }
    }
}

app_error_t can_guard_get_status(can_port_node_t node, can_guard_status_t *status)
{
    if (((uint32_t)node >= (uint32_t)CAN_PORT_NODE_COUNT) || (status == NULL)) {
        return APP_ERR_PARAM;
    }

    *status = s_guard[node].status;
    return APP_OK;
}
