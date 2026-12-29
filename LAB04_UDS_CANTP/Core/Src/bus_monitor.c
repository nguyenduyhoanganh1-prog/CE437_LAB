/**
 * @file  bus_monitor.c
 * @brief Logs CAN errors when they change, and the counters every 10 s.
 */
#include "bus_monitor.h"

#include "app_timing.h"
#include "can_guard.h"
#include "can_port.h"
#include "diag_link.h"
#include "diag_log.h"

#define CHECK_PERIOD_MS  (100U)
#define REPORT_PERIOD_MS (10000U)

typedef enum { BUS_STOPPED = 0, BUS_ACTIVE, BUS_PASSIVE, BUS_OFF } bus_state_t;

/* What the last log lines said. */
typedef struct {
    bus_state_t state;
    can_guard_status_t guard;
    uint32_t lost; /* Queue drops and FIFO overruns. */
} seen_t;

static seen_t s_seen[CAN_PORT_NODE_COUNT];
static periodic_t s_check_timer;
static periodic_t s_report_timer;

static bus_state_t state_of(const can_port_stats_t *stats)
{
    bus_state_t state = BUS_ACTIVE;

    if (!stats->started) {
        state = BUS_STOPPED;
    } else if (stats->bus_off) {
        state = BUS_OFF;
    } else if (stats->error_passive) {
        state = BUS_PASSIVE;
    } else {
        /* Keep BUS_ACTIVE. */
    }
    return state;
}

static const char *state_text(bus_state_t state)
{
    static const char *const texts[] = {
        [BUS_STOPPED] = "STOPPED", [BUS_ACTIVE] = "active", [BUS_PASSIVE] = "ERROR-PASSIVE",
        [BUS_OFF] = "BUS-OFF",
    };

    return texts[state];
}

static const char *guard_text(can_guard_state_t state)
{
    static const char *const texts[] = {
        [CAN_GUARD_OK] = "recovered",
        [CAN_GUARD_WAITING] = "restart scheduled",
        [CAN_GUARD_GAVE_UP] = "gave up, fix the bus and type RECOVER",
    };

    return texts[state];
}

static unsigned int controller(can_port_node_t node)
{
    return (unsigned int)node + 1U;
}

static bool collect(can_port_node_t node, can_port_stats_t *stats, can_guard_status_t *guard)
{
    return (can_port_get_stats(node, stats) == APP_OK) &&
           (can_guard_get_status(node, guard) == APP_OK);
}

static void check(can_port_node_t node)
{
    seen_t *seen = &s_seen[node];
    can_port_stats_t stats;
    can_guard_status_t guard;
    bus_state_t state;
    uint32_t lost;

    if (!collect(node, &stats, &guard)) {
        return;
    }
    state = state_of(&stats);
    lost = stats.rx_dropped + stats.rx_overrun;

    if (state != seen->state) {
        diag_log("BUS", "CAN%u %s TEC=%u REC=%u bus-off count=%lu", controller(node),
                 state_text(state), (unsigned int)stats.tec, (unsigned int)stats.rec,
                 (unsigned long)stats.bus_off_count);
    }
    /* attempts going back to zero after a stable time is not worth a line. */
    if ((guard.state != seen->guard.state) || (guard.attempts > seen->guard.attempts)) {
        diag_log("BUS", "CAN%u %s, attempt %lu/%u", controller(node), guard_text(guard.state),
                 (unsigned long)guard.attempts, (unsigned int)CAN_GUARD_MAX_ATTEMPTS);
    }
    if (lost != seen->lost) {
        diag_log("BUS", "CAN%u frames lost: queue full=%lu FIFO overrun=%lu", controller(node),
                 (unsigned long)stats.rx_dropped, (unsigned long)stats.rx_overrun);
    }
    *seen = (seen_t){.state = state, .guard = guard, .lost = lost};
}

app_error_t bus_monitor_init(uint32_t now_ms)
{
    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        /* A node that did not start differs from this and is logged at once. */
        s_seen[i] = (seen_t){.state = BUS_ACTIVE};
    }
    if (periodic_init(&s_check_timer, CHECK_PERIOD_MS, now_ms) != APP_OK) {
        return APP_ERR_PARAM;
    }
    return periodic_init(&s_report_timer, REPORT_PERIOD_MS, now_ms);
}

void bus_monitor_process(uint32_t now_ms, bool quiet)
{
    if (periodic_is_due(&s_check_timer, now_ms)) {
        check(CAN_PORT_NODE1);
        check(CAN_PORT_NODE2);
    }
    if (periodic_is_due(&s_report_timer, now_ms) && !quiet) {
        bus_monitor_report();
    }
}

void bus_monitor_report(void)
{
    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        const can_port_node_t node = (can_port_node_t)i;
        can_port_stats_t stats;
        can_guard_status_t guard;
        diag_link_stats_t link;

        if (!collect(node, &stats, &guard) || (diag_link_get_stats(node, &link) != APP_OK)) {
            continue;
        }
        diag_log("STAT",
                 "CAN%u %s tx=%lu rx=%lu rejected=%lu full=%lu overrun=%lu tp_err=%lu "
                 "no_ack=%lu TEC=%u REC=%u bus-off=%lu",
                 controller(node), state_text(state_of(&stats)), (unsigned long)stats.tx_frames,
                 (unsigned long)stats.rx_frames, (unsigned long)link.rejected,
                 (unsigned long)stats.rx_dropped, (unsigned long)stats.rx_overrun,
                 (unsigned long)link.tp_errors, (unsigned long)link.link_errors,
                 (unsigned int)stats.tec, (unsigned int)stats.rec,
                 (unsigned long)stats.bus_off_count);
    }
}

bool bus_monitor_is_faulty(void)
{
    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        can_port_stats_t stats;

        if ((can_port_get_stats((can_port_node_t)i, &stats) != APP_OK) ||
            (state_of(&stats) != BUS_ACTIVE)) {
            return true;
        }
    }
    return false;
}
