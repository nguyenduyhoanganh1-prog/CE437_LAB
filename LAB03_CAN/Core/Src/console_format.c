/**
 * @file  console_format.c
 * @brief Text of every log line.
 */
#include "console_format.h"

#include <stdarg.h>
#include <stdio.h>

#define LINE_END_SIZE   (3U) /* CR, LF and NUL. */
#define MIN_BUFFER_SIZE (LINE_END_SIZE + 1U)
#define MS_PER_SECOND   (1000U)
#define GAP_TEXT_SIZE   (12U)

/* printf-style body, then CR LF, cut to fit. Returns the length without NUL. */
__attribute__((format(printf, 3, 4)))
static size_t format_line(char *buffer, size_t size, const char *format, ...)
{
    va_list args;
    int written;
    size_t length;

    if ((buffer == NULL) || (size < MIN_BUFFER_SIZE)) {
        return 0U;
    }

    va_start(args, format);
    written = vsnprintf(buffer, size - (LINE_END_SIZE - 1U), format, args);
    va_end(args);
    if (written < 0) {
        return 0U;
    }

    length = (size_t)written;
    if (length > (size - LINE_END_SIZE)) {
        length = size - LINE_END_SIZE;
    }
    buffer[length] = '\r';
    buffer[length + 1U] = '\n';
    buffer[length + 2U] = '\0';
    return length + 2U;
}

static const char *ok_text(bool ok)
{
    return ok ? "OK" : "ERR";
}

static const char *yes_text(bool yes)
{
    return yes ? "YES" : "NO";
}

static const char *timeout_text(bool timeout)
{
    return timeout ? " TIMEOUT" : "";
}

static unsigned long ul(uint32_t value)
{
    return (unsigned long)value;
}

console_node_state_t console_format_node_state(const can_port_stats_t *stats)
{
    console_node_state_t state = CONSOLE_NODE_ACTIVE;

    if (!stats->started) {
        state = CONSOLE_NODE_STOPPED;
    } else if (stats->bus_off) {
        state = CONSOLE_NODE_BUS_OFF;
    } else if (stats->error_passive) {
        state = CONSOLE_NODE_PASSIVE;
    } else {
        /* Active. */
    }
    return state;
}

static const char *state_text(const can_port_stats_t *stats)
{
    const char *text = "ACTIVE";

    switch (console_format_node_state(stats)) {
    case CONSOLE_NODE_STOPPED:
        text = "STOPPED";
        break;
    case CONSOLE_NODE_PASSIVE:
        text = "PASSIVE";
        break;
    case CONSOLE_NODE_BUS_OFF:
        text = "BUS-OFF";
        break;
    case CONSOLE_NODE_ACTIVE:
    default:
        break;
    }
    return text;
}

static void gap_text(char *buffer, size_t size, const can_counter_result_t *counter)
{
    switch (counter->status) {
    case CAN_COUNTER_FIRST:
        (void)snprintf(buffer, size, "FIRST");
        break;
    case CAN_COUNTER_REPEAT:
        (void)snprintf(buffer, size, "REPEAT");
        break;
    case CAN_COUNTER_GAP:
        (void)snprintf(buffer, size, "GAP(%u)", (unsigned int)counter->missed);
        break;
    case CAN_COUNTER_OK:
    default:
        (void)snprintf(buffer, size, "OK");
        break;
    }
}

size_t console_format_rx(char *buffer, size_t size, const console_data_t *data)
{
    char gap[GAP_TEXT_SIZE];

    if (data == NULL) {
        return 0U;
    }
    if (!data->app.has_request) {
        return format_line(buffer, size, "[RX] CAN1 id=0x0A2 waiting");
    }

    gap_text(gap, sizeof(gap), &data->app.counter);
    return format_line(buffer, size, "[RX] CAN1 id=0x0A2 dlc=8 b0=0x%02X b1=0x%02X ctr=0x%X gap=%s%s",
                       (unsigned int)data->app.request.value0,
                       (unsigned int)data->app.request.value1,
                       (unsigned int)data->app.request.counter, gap,
                       timeout_text(data->app.request_timeout));
}

size_t console_format_tx(char *buffer, size_t size, const console_data_t *data)
{
    if (data == NULL) {
        return 0U;
    }
    if (data->app.response.id != CAN_FRAMES_RESPONSE_ID) {
        return format_line(buffer, size, "[TX] CAN1 id=0x012 waiting");
    }
    if (data->app.tx_timeout) { /* Do not show an old jitter as if it were new. */
        return format_line(buffer, size, "[TX] CAN1 id=0x012 STOPPED");
    }

    return format_line(buffer, size, "[TX] CAN1 id=0x012 cycle=%ums b2=0x%02X crc=0x%02X jitter=%+ldus",
                       (unsigned int)CAN_FRAMES_RESPONSE_PERIOD_MS,
                       (unsigned int)data->app.response.data[2],
                       (unsigned int)data->app.response.data[7],
                       (long)data->app.jitter.last_us);
}

size_t console_format_ack(char *buffer, size_t size, const console_data_t *data)
{
    if (data == NULL) {
        return 0U;
    }
    if (!data->app.has_response) {
        return format_line(buffer, size, "[ACK] CAN2 id=0x012 waiting");
    }

    if (data->app.response_timeout) { /* The last verdict is no longer valid. */
        return format_line(buffer, size, "[ACK] CAN2 id=0x012 sum=- crc=- app=STALE");
    }

    return format_line(buffer, size, "[ACK] CAN2 id=0x012 sum=%s crc=%s app=%s",
                       ok_text(data->app.check.sum_ok), ok_text(data->app.check.crc_ok),
                       ok_text(data->app.check.app_ok));
}

size_t console_format_stat(char *buffer, size_t size, const console_data_t *data)
{
    uint32_t rx_errors = 0U;
    uint32_t tx_errors = 0U;
    uint32_t overruns = 0U;
    uint32_t bus_offs = 0U;

    if (data == NULL) {
        return 0U;
    }

    for (uint32_t i = 0U; i < (uint32_t)CAN_PORT_NODE_COUNT; i++) {
        const can_port_stats_t *node = &data->node[i];

        /* tx_errors can exceed bus_errors, so never subtract below zero. */
        rx_errors += (node->bus_errors > node->tx_errors) ? (node->bus_errors - node->tx_errors)
                                                          : 0U;
        tx_errors += node->tx_errors;
        overruns += node->rx_overrun;
        bus_offs += node->bus_off_count;
    }
    return format_line(buffer, size, "[STAT] rx_err=%lu tx_err=%lu overrun=%lu bus_off=%lu",
                       ul(rx_errors), ul(tx_errors), ul(overruns), ul(bus_offs));
}

size_t console_format_can(char *buffer, size_t size, const console_data_t *data)
{
    if (data == NULL) {
        return 0U;
    }
    return format_line(buffer, size, "[CAN] bitrate=500k standard=11bit mode=normal CAN1=%s CAN2=%s",
                       ok_text(data->node[CAN_PORT_NODE1].started),
                       ok_text(data->node[CAN_PORT_NODE2].started));
}

size_t console_format_counter(char *buffer, size_t size, const console_data_t *data)
{
    if (data == NULL) {
        return 0U;
    }
    return format_line(buffer, size, "[EVT] CAN1 counter gaps=%lu repeats=%lu missed=%lu",
                       ul(data->app.counter_gaps), ul(data->app.counter_repeats),
                       ul(data->app.frames_missed));
}

size_t console_format_timeout(char *buffer, size_t size, const console_data_t *data)
{
    if (data == NULL) {
        return 0U;
    }
    return format_line(buffer, size, "[EVT] timeout 0x0A2=%s 0x012=%s",
                       yes_text(data->app.request_timeout), yes_text(data->app.response_timeout));
}

size_t console_format_bus(char *buffer, size_t size, const console_data_t *data,
                          can_port_node_t node)
{
    const can_port_stats_t *stats;

    if ((data == NULL) || ((uint32_t)node >= (uint32_t)CAN_PORT_NODE_COUNT)) {
        return 0U;
    }

    stats = &data->node[node];
    return format_line(buffer, size, "[BUS] CAN%u state=%s tec=%u rec=%u", (unsigned int)node + 1U,
                       state_text(stats), (unsigned int)stats->tec, (unsigned int)stats->rec);
}

static const char *guard_text(const can_guard_status_t *guard)
{
    const char *text = "OK";

    if (guard->state == CAN_GUARD_WAITING) {
        text = "WAITING";
    } else if (guard->state == CAN_GUARD_GAVE_UP) {
        text = "GAVE-UP";
    } else {
        /* OK. */
    }
    return text;
}

size_t console_format_guard(char *buffer, size_t size, const console_data_t *data,
                            can_port_node_t node)
{
    const can_guard_status_t *guard;

    if ((data == NULL) || ((uint32_t)node >= (uint32_t)CAN_PORT_NODE_COUNT)) {
        return 0U;
    }

    guard = &data->guard[node];
    return format_line(buffer, size, "[REC] CAN%u recovery=%s attempts=%lu/%u recovered=%lu",
                       (unsigned int)node + 1U, guard_text(guard), ul(guard->attempts),
                       (unsigned int)CAN_GUARD_MAX_ATTEMPTS, ul(guard->recoveries));
}

size_t console_format_arbitration(char *buffer, size_t size, const console_data_t *data)
{
    const app_can_arb_t *arb;
    const char *verdict = "UNCLEAR";

    if (data == NULL) {
        return 0U;
    }

    arb = &data->app.arbitration;
    if (arb->state == APP_CAN_ARB_PASS) {
        verdict = "PASS 0x012 won";
    } else if (arb->state == APP_CAN_ARB_FAIL) {
        verdict = "FAIL 0x0A2 won";
    } else {
        /* Unclear. */
    }
    return format_line(buffer, size, "[ARB] run=%lu 0x012 at +%luus, 0x0A2 at +%luus: %s",
                       ul(arb->runs), ul(arb->response_us), ul(arb->request_us), verdict);
}

size_t console_format_trace(char *buffer, size_t size, const can_trace_entry_t *entry)
{
    const uint8_t *d;

    if (entry == NULL) {
        return 0U;
    }

    d = entry->frame.data;
    return format_line(buffer, size,
                       "[TRACE] t=%luus CAN%u<- 0x%03X %u %02X %02X %02X %02X %02X %02X %02X %02X dt=%luus",
                       ul(entry->time_us), (unsigned int)entry->node + 1U,
                       (unsigned int)entry->frame.id, (unsigned int)entry->frame.dlc,
                       (unsigned int)d[0], (unsigned int)d[1], (unsigned int)d[2],
                       (unsigned int)d[3], (unsigned int)d[4], (unsigned int)d[5],
                       (unsigned int)d[6], (unsigned int)d[7], ul(entry->delta_us));
}

/* ---------- STATUS reply ---------- */

static size_t status_node_traffic(char *buffer, size_t size, const console_data_t *data,
                                  can_port_node_t node)
{
    const can_port_stats_t *s = &data->node[node];

    return format_line(buffer, size,
                       "[STATUS] CAN%u state=%s rx=%lu tx=%lu dropped=%lu overrun=%lu rejected=%lu",
                       (unsigned int)node + 1U, state_text(s), ul(s->rx_frames), ul(s->tx_frames),
                       ul(s->rx_dropped), ul(s->rx_overrun), ul(s->tx_rejected));
}

static size_t status_node_errors(char *buffer, size_t size, const console_data_t *data,
                                 can_port_node_t node)
{
    const can_port_stats_t *s = &data->node[node];

    return format_line(buffer, size,
                       "[STATUS] CAN%u tx_err=%lu bus_err=%lu bus_off=%lu tec=%u rec=%u",
                       (unsigned int)node + 1U, ul(s->tx_errors), ul(s->bus_errors),
                       ul(s->bus_off_count), (unsigned int)s->tec, (unsigned int)s->rec);
}

static size_t status_jitter(char *buffer, size_t size, const console_data_t *data)
{
    const jitter_stats_t *j = &data->app.jitter;

    return format_line(buffer, size,
                       "[STATUS] jitter n=%lu last=%+ldus min=%+ldus max=%+ldus over_1ms=%lu",
                       ul(j->samples), (long)j->last_us, (long)j->min_us, (long)j->max_us,
                       ul(j->over_limit));
}

static size_t status_frames(char *buffer, size_t size, const console_data_t *data)
{
    const can_request_t *q = &data->app.request;
    const uint8_t *d = data->app.response.data;

    return format_line(buffer, size,
                       "[STATUS] 0x0A2=%02X %02X ctr=%X 0x012=%02X %02X %02X %02X %02X %02X %02X %02X",
                       (unsigned int)q->value0, (unsigned int)q->value1, (unsigned int)q->counter,
                       (unsigned int)d[0], (unsigned int)d[1], (unsigned int)d[2],
                       (unsigned int)d[3], (unsigned int)d[4], (unsigned int)d[5],
                       (unsigned int)d[6], (unsigned int)d[7]);
}

size_t console_format_status(char *buffer, size_t size, const console_data_t *data,
                             uint32_t index)
{
    size_t length = 0U;

    if (data == NULL) {
        return 0U;
    }

    switch (index) {
    case 0U:
        length = format_line(buffer, size, "[STATUS] uptime=%lus crc_fault=%s",
                             ul(data->now_ms / MS_PER_SECOND),
                             data->app.crc_fault ? "ON" : "OFF");
        break;
    case 1U:
        length = status_node_traffic(buffer, size, data, CAN_PORT_NODE1);
        break;
    case 2U:
        length = status_node_errors(buffer, size, data, CAN_PORT_NODE1);
        break;
    case 3U:
        length = status_node_traffic(buffer, size, data, CAN_PORT_NODE2);
        break;
    case 4U:
        length = status_node_errors(buffer, size, data, CAN_PORT_NODE2);
        break;
    case 5U:
        length = format_line(buffer, size,
                             "[STATUS] app req_rx=%lu rsp_rx=%lu gaps=%lu repeats=%lu missed=%lu",
                             ul(data->app.requests_rx), ul(data->app.responses_rx),
                             ul(data->app.counter_gaps), ul(data->app.counter_repeats),
                             ul(data->app.frames_missed));
        break;
    case 6U:
        length = format_line(buffer, size,
                             "[STATUS] app sum_err=%lu crc_err=%lu bad=%lu skipped=%lu",
                             ul(data->app.sum_errors), ul(data->app.crc_errors),
                             ul(data->app.bad_frames), ul(data->app.skipped_periods));
        break;
    case 7U:
        length = status_jitter(buffer, size, data);
        break;
    case 8U:
        length = status_frames(buffer, size, data);
        break;
    case 9U:
        length = format_line(buffer, size, "[STATUS] uart tx_err=%lu rx_err=%lu rx_dropped=%lu",
                             ul(data->uart.tx_errors), ul(data->uart.rx_errors),
                             ul(data->uart.rx_dropped));
        break;
    case 10U:
        length = format_line(buffer, size, "[STATUS] trace=%s dropped=%lu",
                             data->trace_on ? "ON" : "OFF", ul(data->trace_dropped));
        break;
    case 11U:
        length = console_format_guard(buffer, size, data, CAN_PORT_NODE1);
        break;
    case 12U:
        length = console_format_guard(buffer, size, data, CAN_PORT_NODE2);
        break;
    default:
        break;
    }
    return length;
}
