/**
 * @file  display_port.h
 * @brief Content of the LCD: header, values of both channels, storage, graph.
 */
#ifndef DISPLAY_PORT_H
#define DISPLAY_PORT_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "record.h"
#include "storage_port.h"

/** @brief Start the panel; it needs about half a second, without blocking. */
app_error_t display_port_init(uint32_t now_ms);

/** @brief Show a new measurement: the graph at once, the numbers 5 times per second. */
void display_port_show_record(const record_t *record, uint32_t now_ms);

/** @brief Show the state of the system. Only changes are drawn. */
void display_port_show_status(const storage_status_t *storage, uint32_t qdrop, uint32_t adc_errors);

/** @brief Draw at most one character or graph column. Call from the main loop. */
void display_port_process(uint32_t now_ms);

/** @brief The first complete picture is on the glass. */
bool display_port_is_ready(void);

/** @brief SPI error: the display stays off, everything else goes on. */
bool display_port_has_failed(void);

#endif /* DISPLAY_PORT_H */
