/* Logs CAN errors when they change, and the counters every 10 s. */
#ifndef BUS_MONITOR_H
#define BUS_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"

/* Start monitoring. Call after can_port_init() and can_guard_init(). */
app_error_t bus_monitor_init(uint32_t now_ms);

/* Log changes and the periodic counters. Call in every loop. */
void bus_monitor_process(uint32_t now_ms, bool quiet);

/* Log one [STAT] line per controller now. */
void bus_monitor_report(void);

/* True while any controller is stopped, error-passive or bus-off. */
bool bus_monitor_is_faulty(void);

#endif /* BUS_MONITOR_H */
