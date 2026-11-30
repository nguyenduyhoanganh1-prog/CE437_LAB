/**
 * @file  console_format.h
 * @brief Text of every log line. Pure logic, no hardware.
 *
 * Each function writes one line ending in CR LF and returns its length without
 * the NUL. A line that does not fit is cut but still ends in CR LF.
 */
#ifndef CONSOLE_FORMAT_H
#define CONSOLE_FORMAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_can.h"
#include "can_guard.h"
#include "can_port.h"
#include "can_trace.h"
#include "uart_port.h"

#define CONSOLE_LINE_SIZE (160U)

/** Everything a log line may need, collected once per line. */
typedef struct {
    uint32_t now_ms;
    app_can_status_t app;
    can_port_stats_t node[CAN_PORT_NODE_COUNT];
    can_guard_status_t guard[CAN_PORT_NODE_COUNT];
    uart_port_stats_t uart;
    uint32_t trace_dropped;
    bool trace_on;
} console_data_t;

typedef enum {
    CONSOLE_NODE_STOPPED = 0,
    CONSOLE_NODE_ACTIVE,
    CONSOLE_NODE_PASSIVE,
    CONSOLE_NODE_BUS_OFF
} console_node_state_t;

/** @brief Error state of a node. @p stats must not be NULL. */
console_node_state_t console_format_node_state(const can_port_stats_t *stats);

size_t console_format_rx(char *buffer, size_t size, const console_data_t *data);
size_t console_format_tx(char *buffer, size_t size, const console_data_t *data);
size_t console_format_ack(char *buffer, size_t size, const console_data_t *data);
size_t console_format_stat(char *buffer, size_t size, const console_data_t *data);

/** @brief Start-up line with the CAN configuration and the start result. */
size_t console_format_can(char *buffer, size_t size, const console_data_t *data);

/** @brief Counter anomaly totals. */
size_t console_format_counter(char *buffer, size_t size, const console_data_t *data);

/** @brief Receive timeouts of both nodes. */
size_t console_format_timeout(char *buffer, size_t size, const console_data_t *data);

/** @brief Error state of one node. */
size_t console_format_bus(char *buffer, size_t size, const console_data_t *data,
                          can_port_node_t node);

/** @brief Bus-off recovery state of one node. */
size_t console_format_guard(char *buffer, size_t size, const console_data_t *data,
                            can_port_node_t node);

/** @brief Result of the arbitration test. */
size_t console_format_arbitration(char *buffer, size_t size, const console_data_t *data);

/** @brief One traced frame. */
size_t console_format_trace(char *buffer, size_t size, const can_trace_entry_t *entry);

/**
 * @brief Line @p index of the STATUS reply.
 *
 * @return Length, or 0 when there is no such line.
 */
size_t console_format_status(char *buffer, size_t size, const console_data_t *data,
                             uint32_t index);

#endif /* CONSOLE_FORMAT_H */
