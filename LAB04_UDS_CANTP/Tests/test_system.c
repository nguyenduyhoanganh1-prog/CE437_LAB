/**
 * @file  test_system.c
 * @brief Host tests of the whole application: UART text in, log text out.
 *
 * Everything above can_port, uart_port and adc_port is the real firmware code.
 * The two CAN controllers are replaced by a simulated bus that delivers a frame
 * one millisecond after it was sent. Tests T1..T9 follow the lab sheet.
 *
 * NOT part of the firmware build. Run with: sh Tests/run_tests.sh
 */
#include <stdlib.h>
#include <string.h>

#include "adc_port.h"
#include "bus_monitor.h"
#include "can_guard.h"
#include "can_port.h"
#include "check.h"
#include "console.h"
#include "diag_link.h"
#include "diag_log.h"
#include "dwt_clock.h"
#include "ecu_app.h"
#include "frame_queue.h"
#include "rtt_term.h"
#include "tester_app.h"
#include "uart_port.h"

#define LOG_SIZE  (65536U)
#define WIRE_SIZE (64U)

static struct {
    uint32_t now;
    char log[LOG_SIZE];
    size_t log_length;
    bool log_full;
    const char *input;
    can_frame_t wire[WIRE_SIZE]; /* Every frame that reached the other node. */
    uint32_t wire_ms[WIRE_SIZE];
    uint32_t wire_count;
    frame_queue_t queue[CAN_PORT_NODE_COUNT];
    can_frame_t mailbox[CAN_PORT_NODE_COUNT];
    bool pending[CAN_PORT_NODE_COUNT];
    can_port_stats_t stats[CAN_PORT_NODE_COUNT];
    bool disconnected;
    bool ecu_mute; /* Answers of the ECU are lost although acknowledged. */
    app_error_t abort_result;
    uint32_t aborts;
    uint16_t adc;
    bool adc_configured;
} sim;

/* ---------- Simulated hardware ---------- */

app_error_t can_port_send(can_port_node_t node, const can_frame_t *frame)
{
    if (!sim.stats[node].started) {
        return APP_ERR_STATE;
    }
    if (sim.pending[node]) {
        return APP_ERR_BUSY;
    }
    sim.mailbox[node] = *frame;
    sim.pending[node] = true;
    return APP_OK;
}

bool can_port_tx_idle(can_port_node_t node) { return !sim.pending[node]; }

app_error_t can_port_abort_tx(can_port_node_t node)
{
    sim.aborts++;
    if (sim.abort_result == APP_OK) {
        sim.pending[node] = false;
    }
    return sim.abort_result;
}

app_error_t can_port_recover(can_port_node_t node)
{
    sim.stats[node].started = !sim.disconnected;
    sim.stats[node].bus_off = sim.disconnected;
    return APP_OK;
}

app_error_t can_port_receive(can_port_node_t node, can_frame_t *frame)
{
    return frame_queue_pop(&sim.queue[node], frame);
}

app_error_t can_port_get_stats(can_port_node_t node, can_port_stats_t *stats)
{
    *stats = sim.stats[node];
    return APP_OK;
}

static void deliver(can_port_node_t from)
{
    const can_port_node_t to = (from == CAN_PORT_NODE1) ? CAN_PORT_NODE2 : CAN_PORT_NODE1;

    if (!sim.pending[from] || sim.disconnected || !sim.stats[to].started) {
        return; /* Nobody acknowledges: the mailbox stays occupied. */
    }
    sim.pending[from] = false;
    sim.stats[from].tx_frames++;
    if ((from == CAN_PORT_NODE2) && sim.ecu_mute) {
        return;
    }
    sim.wire[sim.wire_count % WIRE_SIZE] = sim.mailbox[from];
    sim.wire_ms[sim.wire_count % WIRE_SIZE] = sim.now;
    sim.wire_count++;
    if (frame_queue_push(&sim.queue[to], &sim.mailbox[from]) == APP_OK) {
        sim.stats[to].rx_frames++;
    }
}

app_error_t uart_port_write(const char *text, size_t length)
{
    if (sim.log_full || ((sim.log_length + length) >= LOG_SIZE)) {
        return APP_ERR_FULL;
    }
    memcpy(&sim.log[sim.log_length], text, length);
    sim.log_length += length;
    sim.log[sim.log_length] = '\0';
    return APP_OK;
}

app_error_t uart_port_read(uint8_t *byte)
{
    if ((sim.input == NULL) || (*sim.input == '\0')) {
        return APP_ERR_EMPTY;
    }
    *byte = (uint8_t)*sim.input;
    sim.input++;
    return APP_OK;
}

void uart_port_poll(void) {}

app_error_t uart_port_get_stats(uart_port_stats_t *stats)
{
    *stats = (uart_port_stats_t){0};
    return APP_OK;
}

bool adc_port_is_configured(void) { return sim.adc_configured; }

app_error_t adc_port_read(uint16_t *raw)
{
    *raw = sim.adc;
    return sim.adc_configured ? APP_OK : APP_ERR_STATE;
}

uint32_t dwt_clock_cycles(void) { return sim.now * 168001U; }

/* ---------- Same steps as app_start() and app_run() in main.c ---------- */

static void run(uint32_t ms)
{
    for (uint32_t i = 0U; i < ms; i++) {
        bool typing;

        sim.now++;
        deliver(CAN_PORT_NODE1);
        deliver(CAN_PORT_NODE2);
        typing = console_is_typing(sim.now);
        diag_log_set_time(sim.now);
        can_guard_process(sim.now);
        diag_link_process(sim.now);
        ecu_app_process(sim.now);
        tester_app_process(sim.now, typing);
        console_process(sim.now);
        bus_monitor_process(sim.now, typing);
    }
}

static void boot(bool adc_configured)
{
    memset(&sim, 0, sizeof(sim));
    sim.now = 100U;
    sim.adc = 2080U;
    sim.adc_configured = adc_configured;
    sim.stats[0].started = true;
    sim.stats[1].started = true;
    diag_log_set_time(sim.now);
    CHECK(ecu_app_init() == APP_OK);
    CHECK(tester_app_init(adc_port_is_configured(), sim.now) == APP_OK);
    CHECK(diag_link_init(tester_app_on_event, ecu_app_on_event) == APP_OK);
    can_guard_init(sim.now);
    CHECK(bus_monitor_init(sim.now) == APP_OK);
    rtt_term_init(); /* main.c starts it first, before anything can log. */
    console_init();
}

static void clear_log(void)
{
    sim.log_length = 0U;
    sim.log[0] = '\0';
    sim.wire_count = 0U;
}

/* Type one or more lines and let the application work for a while. */
static void type(const char *text, uint32_t ms)
{
    clear_log();
    sim.input = text;
    run(ms);
}

static bool logged(const char *text)
{
    return strstr(sim.log, text) != NULL;
}

static uint32_t count(const char *text)
{
    uint32_t n = 0U;

    for (const char *p = strstr(sim.log, text); p != NULL; p = strstr(p + 1, text)) {
        n++;
    }
    return n;
}

static bool wire_is(uint32_t index, uint32_t id, const uint8_t expected[8])
{
    return (index < sim.wire_count) && (sim.wire[index].id == id) &&
           (sim.wire[index].dlc == 8U) && (memcmp(sim.wire[index].data, expected, 8U) == 0);
}

static bool config_is(const uint8_t expected[6])
{
    return memcmp(ecu_app_get_status(sim.now).config, expected, 6U) == 0;
}

static sec_state_t security(void)
{
    return ecu_app_get_status(sim.now).security;
}

static const uint8_t s_start[6] = {1, 2, 3, 4, 5, 6};
static const uint8_t s_mid[6] = {0};

/* Start without the periodic read, so that only the typed commands are seen. */
static void boot_quiet(void)
{
    boot(true);
    type("AUTO OFF\r", 5U);
    CHECK(logged("[OK] periodic READ off"));
}

static void boot_unlocked(void)
{
    boot_quiet();
    type("SECURE\r", 50U);
    CHECK(security() == SEC_UNLOCKED);
}

/* ---------- Test matrix of the lab sheet ---------- */

static void test_t1_boot(void)
{
    boot(true);
    CHECK(logged("     100 [BOOT] Lab4 UDS/CanTp | UART=115200-8-N-1\r\n"));
    CHECK(logged("[CAN] CAN1 Tester 500k tx=712 rx=7A2 | CAN2 ECU tx=7A2 rx=712\r\n"));
    CHECK(logged("ECU starts Locked"));
    CHECK(security() == SEC_LOCKED);
    CHECK(!bus_monitor_is_faulty());
    CHECK(config_is(s_start));
}

static void test_t2_read_f001(void)
{
    const uint8_t request[8] = {0x03, 0x22, 0xF0, 0x01, 0x55, 0x55, 0x55, 0x55};
    const uint8_t response[8] = {0x06, 0x62, 0xF0, 0x01, 0x08, 0x20, 0x01, 0x55};

    boot_quiet();
    type("read f001\r\n", 50U);
    CHECK(wire_is(0U, 0x712U, request));
    CHECK(wire_is(1U, 0x7A2U, response));
    CHECK(sim.wire_count == 2U);
    CHECK(logged("[REQ] READ | UDS=22 F0 01"));
    CHECK(logged("[CAN1-TX] id=712 dlc=8 data=03 22 F0 01 55 55 55 55"));
    CHECK(logged("[CAN2-RX] SF len=3 pdu=22 F0 01"));
    CHECK(logged("[CAN2-TX] id=7A2 dlc=8 data=06 62 F0 01 08 20 01 55"));
    CHECK(logged("[RSP] F001 raw=2080 mV=1676 state=OK t="));
    sim.adc = 100U;
    type("READ F001\r", 50U);
    CHECK(logged("raw=100 mV=80 state=LOW"));
    sim.adc = 4000U;
    type("READ F001\r", 50U);
    CHECK(logged("raw=4000 mV=3223 state=HIGH"));
}

static void test_t2_periodic_read(void)
{
    boot(true);
    clear_log();
    run(5050U); /* Leave time for the last answer. */
    CHECK(count("[RSP] F001 raw=2080") == 5U);
    CHECK(count("[CAN1-TX]") == 0U); /* One line per second only. */
    type("READ F0", 3000U);          /* No log lines while a command is typed. */
    CHECK(!logged("[RSP]"));
    type("01\r", 50U);
    CHECK(count("[RSP] F001") == 1U);
    run(1000U);
    CHECK(count("[RSP] F001") == 2U);
}

static void test_t3_unknown_did_and_wrong_length(void)
{
    static const char *const commands[] = {"READ 1234\r", "READ F002\r", "RAW 22 F0\r",
                                           "RAW 22F001F002\r", "RAW 3E00\r", "RAW 2E F001 00\r"};

    boot_quiet();
    for (size_t i = 0U; i < (sizeof(commands) / sizeof(commands[0])); i++) {
        type(commands[i], 300U);
        CHECK(logged("refused"));
        CHECK(count("TIMEOUT") == 1U);
        CHECK(sim.wire_count == 1U); /* The ECU stays silent. */
        CHECK(!tester_app_is_busy());
        CHECK(config_is(s_start));
    }
    type("READ 1234\r", 300U);
    CHECK(logged("READ TIMEOUT: no answer to 22 12 34.. on id=7A2 within 150 ms"));
    type("READ F001\r", 50U); /* Everything still works. */
    CHECK(logged("[RSP] F001 raw=2080"));
}

static void test_t4_write_while_locked(void)
{
    boot_quiet();
    type("WRITE MID\r", 300U);
    CHECK(logged("security access denied"));
    CHECK(logged("F002 unchanged = 01 02 03 04 05 06 (ECU Locked)"));
    CHECK(logged("WRITE TIMEOUT"));
    CHECK(sim.wire_count == 3U); /* FF, FC, CF, but no response. */
    CHECK(config_is(s_start));
    CHECK(security() == SEC_LOCKED);
}

static void test_t5_secure(void)
{
    boot_quiet();
    type("SECURE\r", 50U);
    CHECK(sim.wire_count == 4U);
    CHECK((sim.wire[1].data[1] == 0x67U) && (sim.wire[1].data[2] == 0x01U));
    for (uint32_t i = 3U; i < 7U; i++) {
        CHECK(sim.wire[2].data[i] == (uint8_t)(sim.wire[1].data[i] + 1U));
    }
    CHECK((sim.wire[3].data[0] == 0x02U) && (sim.wire[3].data[1] == 0x67U) &&
          (sim.wire[3].data[2] == 0x02U));
    CHECK(logged("[SEC] Locked -> WaitKey"));
    CHECK(logged("[SEC] WaitKey -> Unlocked"));
    CHECK(logged("[RSP] seed="));
    CHECK(logged("[RSP] key accepted"));
    CHECK(security() == SEC_UNLOCKED);
    type("SECURE\r", 300U); /* Already unlocked: refused, and still unlocked. */
    CHECK(logged("conditions not correct"));
    CHECK(security() == SEC_UNLOCKED);
}

static void test_t6_write_while_unlocked(void)
{
    const uint8_t ff[8] = {0x10, 0x09, 0x2E, 0xF0, 0x02, 0x11, 0x22, 0x33};
    const uint8_t fc[8] = {0x30, 0x08, 0x19, 0x55, 0x55, 0x55, 0x55, 0x55};
    const uint8_t cf[8] = {0x21, 0x44, 0x55, 0x66, 0x55, 0x55, 0x55, 0x55};
    const uint8_t response[8] = {0x03, 0x6E, 0xF0, 0x02, 0x55, 0x55, 0x55, 0x55};
    const uint8_t hex[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    const uint8_t left[6] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA};
    const uint8_t right[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

    boot_unlocked();
    type("WRITE HEX 112233445566\r", 100U);
    CHECK(wire_is(0U, 0x712U, ff) && wire_is(1U, 0x7A2U, fc));
    CHECK(wire_is(2U, 0x712U, cf) && wire_is(3U, 0x7A2U, response));
    CHECK(sim.wire_count == 4U);
    CHECK(config_is(hex));
    CHECK(logged("[CAN2-RX] FF len=9 got=6/9"));
    CHECK(logged("[CAN1-RX] FC fs=0 bs=8 stmin=0x19"));
    CHECK(logged("[CAN2-RX] CF sn=1 got=9/9"));
    CHECK(logged("[CAN2-RX] reassembled len=9 pdu=2E F0 02 11 22 33 44 55 66"));
    CHECK(logged("F002 committed = 11 22 33 44 55 66 (ECU Unlocked)"));
    CHECK(logged("[RSP] WRITE F002 accepted"));
    type("WRITE MID\r", 100U);
    CHECK(config_is(s_mid));
    type("WRITE LEFT\r", 100U);
    CHECK(config_is(left));
    type("WRITE RIGHT\r", 100U);
    CHECK(config_is(right));
}

static void test_t7_wrong_key(void)
{
    boot_quiet();
    type("SECURE BAD\r", 300U);
    CHECK(logged("last byte wrong on purpose"));
    CHECK(logged("invalid key"));
    CHECK(logged("SEND KEY TIMEOUT"));
    CHECK(security() == SEC_LOCKED);
    CHECK(ecu_app_get_status(sim.now).lockout_left_ms > 9000U);
    type("SECURE\r", 300U);
    CHECK(logged("lockout not over"));
    CHECK(logged("REQUEST SEED TIMEOUT"));
    CHECK(sim.wire_count == 1U);
    type("READ F001\r", 50U); /* The lockout does not stop the rest. */
    CHECK(logged("[RSP] F001 raw="));
    clear_log();
    run(10000U);
    CHECK(count("lockout over") == 1U);
    type("SECURE\r", 50U);
    CHECK(security() == SEC_UNLOCKED);
}

static void test_t8_transport_faults(void)
{
    boot_unlocked();
    type("TEST SN\rWRITE MID\r", 400U);
    CHECK(logged("TP ERROR wrong SN=2 expected=1, message discarded, got=6/9"));
    CHECK(logged("F002 unchanged"));
    CHECK(logged("WRITE TIMEOUT"));
    CHECK(config_is(s_start));
    type("WRITE MID\r", 100U); /* The fault is used up. */
    CHECK(config_is(s_mid));

    type("TEST DROP\rWRITE RIGHT\r", 400U);
    CHECK(logged("CF sn=1 not sent on purpose"));
    CHECK(logged("TP ERROR timeout waiting for CF, message discarded, got=6/9"));
    CHECK(config_is(s_mid));
    CHECK(security() == SEC_UNLOCKED);
}

static void test_t9_reset_locks(void)
{
    boot_unlocked();
    type("WRITE MID\r", 100U);
    CHECK(config_is(s_mid));
    boot(true);
    CHECK(security() == SEC_LOCKED);
    CHECK(config_is(s_start)); /* Documented policy: F002 lives in RAM. */
}

/* ---------- Bus and other faults ---------- */

static void test_broken_bus_is_not_a_service_timeout(void)
{
    boot_unlocked();
    sim.disconnected = true;
    type("WRITE MID\r", 400U);
    CHECK(logged("WRITE failed in the transport layer: CAN link, no ACK"));
    CHECK(!logged("TIMEOUT"));
    CHECK(sim.aborts == 1U);
    sim.disconnected = false; /* The old request must not come out now. */
    clear_log();
    run(500U);
    CHECK(sim.wire_count == 0U);
    CHECK(config_is(s_start));
    type("READ F001\r", 50U);
    CHECK(logged("[RSP] F001 raw="));

}

static void test_failed_abort_is_retried(void)
{
    boot_quiet();
    sim.disconnected = true;
    sim.abort_result = APP_ERR_HAL; /* For example while the node is restarted. */
    type("SECURE\r", 400U);
    CHECK(count("could not withdraw") == 1U); /* Retried, but logged once. */
    CHECK(count("failed in the transport layer") == 1U);
    CHECK(sim.aborts > 1U);
    CHECK(!tester_app_is_busy());
    sim.abort_result = APP_OK;
    run(2U);
    sim.disconnected = false;
    clear_log();
    run(300U);
    CHECK(sim.wire_count == 0U); /* The old seed request never comes out. */
    CHECK(security() == SEC_LOCKED);
    type("SECURE\r", 50U);
    CHECK(security() == SEC_UNLOCKED);
}

static void test_lost_response_is_a_service_timeout(void)
{
    boot_quiet();
    sim.ecu_mute = true;
    type("READ F001\r", 300U);
    CHECK(logged("READ TIMEOUT"));
    sim.ecu_mute = false;
    type("WRITE MID\r", 1U);
    sim.ecu_mute = true; /* Now the Flow Control is lost. */
    run(300U);
    CHECK(logged("timeout waiting for FC"));
    CHECK(logged("WRITE failed in the transport layer"));
    CHECK(!logged("WRITE TIMEOUT"));
    CHECK(config_is(s_start));
}

static void inject(can_port_node_t node, can_frame_t frame)
{
    CHECK(frame_queue_push(&sim.queue[node], &frame) == APP_OK);
}

static void test_foreign_frames_are_rejected(void)
{
    diag_link_stats_t stats;
    const can_frame_t good = {.id = 0x712U, .dlc = 8U, .data = {0x03, 0x22, 0xF0, 0x01}};
    can_frame_t frame = good;

    boot_quiet();
    clear_log();
    frame.id = 0x713U;
    inject(CAN_PORT_NODE2, frame);
    frame = good;
    frame.extended = true;
    inject(CAN_PORT_NODE2, frame);
    frame = good;
    frame.remote = true;
    inject(CAN_PORT_NODE2, frame);
    frame = good;
    frame.dlc = 4U; /* The payload would fit, but this lab always uses DLC 8. */
    inject(CAN_PORT_NODE2, frame);
    frame = good;
    frame.data[0] = 0x08U;
    inject(CAN_PORT_NODE2, frame);
    run(50U);
    CHECK(count("REJECTED") == 5U);
    CHECK(logged("REJECTED wrong ID or frame type: id=713 dlc=8 data=03 22 F0 01"));
    CHECK(logged("REJECTED wrong DLC: id=712 dlc=4 data=03 22 F0 01"));
    CHECK(sim.wire_count == 0U);
    CHECK(diag_link_get_stats(CAN_PORT_NODE2, &stats) == APP_OK);
    CHECK(logged("REJECTED malformed frame: id=712 dlc=8 data=08 22 F0 01"));
    CHECK(stats.rejected == 5U);

    inject(CAN_PORT_NODE1, (can_frame_t){.id = 0x7A2U, .dlc = 8U, .data = {3, 0x6E, 0xF0, 2}});
    run(5U);
    CHECK(logged("ignored, does not belong to an open request: 6E F0 02"));
}

static void test_negative_and_wrong_responses(void)
{
    boot_quiet();
    sim.ecu_mute = true;
    type("READ F001\r", 5U);
    inject(CAN_PORT_NODE1, (can_frame_t){.id = 0x7A2U, .dlc = 8U, .data = {3, 0x7F, 0x22, 0x31}});
    run(5U);
    CHECK(logged("READ negative response: NRC 31 DID not supported"));
    type("READ F001\r", 5U);
    inject(CAN_PORT_NODE1,
           (can_frame_t){.id = 0x7A2U, .dlc = 8U, .data = {6, 0x62, 0xF0, 1, 0xF8, 0x20, 1}});
    run(5U);
    CHECK(logged("READ F001 invalid data record"));
    type("SECURE\r", 5U);
    inject(CAN_PORT_NODE1, (can_frame_t){.id = 0x7A2U, .dlc = 8U, .data = {3, 0x67, 1, 9}});
    run(5U);
    CHECK(logged("seed has a wrong length"));
    CHECK(!tester_app_is_busy());
}

static void test_bus_off_is_reported_and_bounded(void)
{
    boot_quiet();
    clear_log();
    sim.disconnected = true;
    sim.stats[0].bus_off = true;
    sim.stats[0].bus_off_count = 1U;
    sim.stats[0].tec = 255U;
    run(8000U);
    CHECK(logged("[BUS] CAN1 BUS-OFF TEC=255 REC=0 bus-off count=1"));
    CHECK(count("restart scheduled") == 6U); /* First entry and five attempts. */
    CHECK(count("gave up") == 1U);
    CHECK(bus_monitor_is_faulty());
    sim.disconnected = false;
    type("RECOVER\r", 1000U);
    CHECK(logged("CAN1 active"));
    CHECK(!bus_monitor_is_faulty());

    clear_log();
    sim.stats[1].error_passive = true;
    sim.stats[1].rx_overrun = 2U;
    run(200U);
    CHECK(logged("CAN2 ERROR-PASSIVE"));
    CHECK(logged("CAN2 frames lost: queue full=0 FIFO overrun=2"));
    run(10000U);
    CHECK(count("[STAT] CAN1") == 1U);
}

static void test_stopped_node(void)
{
    boot_quiet();
    sim.stats[0].started = false;
    sim.disconnected = true;
    type("READ F001\r", 300U);
    CHECK(logged("CAN1 STOPPED"));
    CHECK(logged("frame not accepted by CAN driver"));
    CHECK(!tester_app_is_busy());
}

/* ---------- Console ---------- */

static void test_local_commands(void)
{
    boot_quiet();
    type("HELP\r", 5U);
    CHECK(count("[HELP]") == 14U);
    CHECK(logged("tx=712 rx=7A2"));
    type("STATUS\r", 5U);
    CHECK(logged("ECU Locked lockout=0 ms | F002=01 02 03 04 05 06"));
    CHECK(logged("ADC1 ready | periodic READ off"));
    CHECK(sim.wire_count == 0U);
    type("SECURE\r", 50U);
    type("LOCK\r", 5U);
    CHECK(logged("Unlocked -> Locked"));
    CHECK(security() == SEC_LOCKED);
    CHECK(sim.wire_count == 0U); /* LOCK is not a UDS service. */
    type("AUTO ON\r", 2100U);
    CHECK(count("[RSP] F001") == 2U);
    type("\rJUMP\rREAD\rWRITE HEX 1122\r", 5U);
    CHECK(count("[ERR]") == 3U);
}

static void test_pasted_commands_run_in_order(void)
{
    boot_quiet();
    type("SECURE\rWRITE LEFT\rREAD F001\rLOCK\r", 500U);
    CHECK(logged("key accepted"));
    CHECK(logged("F002 committed = AA AA AA AA AA AA"));
    CHECK(logged("[RSP] F001 raw=2080"));
    CHECK(security() == SEC_LOCKED);
}

static void test_echo_and_long_lines(void)
{
    char line[CAN_TP_PDU_MAX * 8U];

    boot_quiet();
    type("ab\b\r", 5U);
    CHECK(strncmp(sim.log, "ab\b \b\r\n", 7U) == 0);
    memset(line, 'A', sizeof(line));
    line[sizeof(line) - 2U] = '\r';
    line[sizeof(line) - 1U] = '\0';
    type(line, 20U);
    CHECK(logged("line too long"));
    run(10U);
    sim.log_full = true;
    sim.input = "STATUS\r";
    run(5U);
    CHECK(diag_log_dropped() > 0U); /* Full UART buffer: counted, not blocking. */
}

static void test_longest_request(void)
{
    boot_quiet();
    type("RAW 22 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F "
         "10 11 12 13 14 15 16 17 18 19 1A 1B 1C 1D 1E 1F\r", 500U);
    CHECK(logged("reassembled len=32"));
    CHECK(sim.wire_count == 6U); /* FF, FC, 4 CF. */
    for (uint32_t i = 3U; i < 6U; i++) {
        CHECK((sim.wire_ms[i] - sim.wire_ms[i - 1U]) >= 25U); /* STmin on the bus. */
    }
    CHECK(logged("wrong length"));
}

static void test_adc_not_configured(void)
{
    boot(false);
    CHECK(logged("ADC1 NOT CONFIGURED"));
    clear_log();
    run(3000U);
    CHECK(!logged("READ")); /* No useless timeout every second. */
    type("READ F001\r", 300U);
    CHECK(logged("conditions not correct"));
    CHECK(logged("READ TIMEOUT"));
}

/* ---------- Values for the display ---------- */

static void test_adc_value_for_the_display(void)
{
    did_adc_t value;

    boot_quiet();
    CHECK(tester_app_get_adc(NULL) == APP_ERR_PARAM);
    CHECK(tester_app_get_adc(&value) == APP_ERR_EMPTY);
    type("READ F001\r", 50U);
    CHECK(tester_app_get_adc(&value) == APP_OK);
    CHECK((value.raw == 2080U) && (value.millivolts == 1676U) && (value.level == DID_ADC_OK));
    type("READ 1234\r", 300U); /* Another DID says nothing about the ADC. */
    CHECK(tester_app_get_adc(&value) == APP_OK);

    sim.ecu_mute = true; /* Timeout: the old value must not look current. */
    type("READ F001\r", 300U);
    CHECK(tester_app_get_adc(&value) == APP_ERR_EMPTY);
    sim.ecu_mute = false;
    type("READ F001\r", 50U);
    CHECK(tester_app_get_adc(&value) == APP_OK);
    sim.disconnected = true; /* The request does not get through. */
    type("READ F001\r", 300U);
    CHECK(tester_app_get_adc(&value) == APP_ERR_EMPTY);
}

static bool progress_is(diag_link_tp_state_t state, uint32_t done, uint32_t length)
{
    const diag_link_progress_t progress = diag_link_get_progress();

    return (progress.state == state) && (progress.done == done) && (progress.length == length);
}

static void test_progress_for_the_display(void)
{
    bool seen_running = false;

    boot_unlocked();
    CHECK(progress_is(DIAG_LINK_TP_NONE, 0U, 0U)); /* Single Frames do not count. */
    type("WRITE MID\r", 0U);
    for (uint32_t ms = 0U; ms < 100U; ms++) { /* The 2 frames are only some ms apart. */
        run(1U);
        seen_running = seen_running || progress_is(DIAG_LINK_TP_RUNNING, 6U, 9U);
    }
    CHECK(seen_running);
    CHECK(progress_is(DIAG_LINK_TP_DONE, 9U, 9U));
    type("READ F001\r", 50U);
    CHECK(progress_is(DIAG_LINK_TP_DONE, 9U, 9U)); /* The last transfer stays visible. */
    type("TEST DROP\rWRITE RIGHT\r", 400U);
    CHECK(progress_is(DIAG_LINK_TP_FAILED, 6U, 9U));
    type("WRITE MID\r", 100U);
    CHECK(progress_is(DIAG_LINK_TP_DONE, 9U, 9U));
    sim.disconnected = true; /* Not even the First Frame arrives. */
    type("WRITE MID\r", 400U);
    CHECK(progress_is(DIAG_LINK_TP_FAILED, 0U, 9U));
}

static void test_bad_arguments(void)
{
    const uint8_t pdu[CAN_TP_PDU_MAX + 1U] = {0};
    char text[4];
    diag_link_stats_t stats;

    boot_quiet();
    CHECK(diag_link_init(NULL, ecu_app_on_event) == APP_ERR_PARAM);
    CHECK(diag_link_init(tester_app_on_event, NULL) == APP_ERR_PARAM);
    CHECK(diag_link_send(CAN_PORT_NODE_COUNT, pdu, 1U, 0U) == APP_ERR_PARAM);
    CHECK(diag_link_get_stats(CAN_PORT_NODE_COUNT, &stats) == APP_ERR_PARAM);
    CHECK(diag_link_get_stats(CAN_PORT_NODE1, NULL) == APP_ERR_PARAM);
    CHECK(tester_app_write(NULL, sim.now) == APP_ERR_PARAM);
    CHECK(tester_app_raw(pdu, sizeof(pdu), sim.now) == APP_ERR_PARAM);
    CHECK(!tester_app_is_busy());
    CHECK(tester_app_read(0xF001U, sim.now) == APP_OK);
    CHECK(tester_app_read(0xF001U, sim.now) == APP_ERR_BUSY);
    CHECK(tester_app_write(pdu, sim.now) == APP_ERR_BUSY);
    CHECK(tester_app_unlock(false, sim.now) == APP_ERR_BUSY);
    CHECK(tester_app_raw(pdu, 1U, sim.now) == APP_ERR_BUSY);

    CHECK(strcmp(diag_log_hex(text, sizeof(text), (const uint8_t[]){0xAB, 0xCD}, 2U), "AB") == 0);
    CHECK(strcmp(diag_log_hex(text, sizeof(text), pdu, 0U), "") == 0);
    CHECK(strcmp(diag_log_hex(NULL, 4U, pdu, 1U), "") == 0);
}

/* Print a short session, to look at the real log. */
static void print_demo(void)
{
    boot(true);
    sim.input = "WRITE MID\rSECURE\rWRITE LEFT\rTEST SN\rWRITE RIGHT\rREAD F001\rSTATUS\r";
    run(900U);
    fputs(sim.log, stdout);
}

/* ---------- Extension tasks ---------- */

static void nrc_on(void)
{
    type("NRC ON\r", 5U);
    CHECK(logged("[OK] NRC mode on"));
}

/* 7F <sid> <nrc> from the ECU, padded like every other frame. */
static bool negative_on_wire(uint32_t index, uint8_t sid, uint8_t nrc)
{
    const uint8_t frame[8] = {3U, 0x7FU, sid, nrc, 0x55U, 0x55U, 0x55U, 0x55U};

    return wire_is(index, 0x7A2U, frame);
}

static void test_ext_nrc_is_off_by_default(void)
{
    boot_quiet();
    type("STATUS\r", 5U);
    CHECK(logged("| NRC off"));
    type("READ 1234\r", 300U);
    CHECK(logged("(NRC 31, not sent)"));
    CHECK(sim.wire_count == 1U);
}

static void test_ext_nrc_for_wrong_requests(void)
{
    boot_quiet();
    nrc_on();
    type("STATUS\r", 5U);
    CHECK(logged("| NRC on"));
    type("READ 1234\r", 300U);
    CHECK(sim.wire_count == 2U);
    CHECK(negative_on_wire(1U, 0x22U, 0x31U));
    CHECK(logged("refused: DID not supported (NRC 31)"));
    CHECK(logged("negative response 7F 22 31 sent"));
    CHECK(logged("READ negative response: NRC 31 DID not supported t="));
    CHECK(!logged("TIMEOUT")); /* The Tester knows at once, without waiting 150 ms. */
    CHECK(!tester_app_is_busy());
    type("RAW 22 F0\r", 300U);
    CHECK(negative_on_wire(1U, 0x22U, 0x13U));
    type("RAW 3E 00\r", 300U);
    CHECK(negative_on_wire(1U, 0x3EU, 0x11U));
    type("NRC OFF\r", 5U);
    CHECK(logged("[OK] NRC mode off"));
    type("READ 1234\r", 300U);
    CHECK((sim.wire_count == 1U) && logged("READ TIMEOUT"));
}

static void test_ext_nrc_for_security(void)
{
    boot_quiet();
    nrc_on();
    type("WRITE MID\r", 300U);
    CHECK(sim.wire_count == 4U); /* FF, FC, CF, 7F. */
    CHECK(negative_on_wire(3U, 0x2EU, 0x33U));
    CHECK(logged("WRITE negative response: NRC 33"));
    CHECK(config_is(s_start));
    type("SECURE BAD\r", 300U);
    CHECK(negative_on_wire(3U, 0x27U, 0x35U)); /* After 27 01, 67 01 .., 27 02 ... */
    CHECK(logged("SEND KEY negative response: NRC 35"));
    type("SECURE\r", 300U); /* Inside the 10 s lockout. */
    CHECK(sim.wire_count == 2U);
    CHECK(negative_on_wire(1U, 0x27U, 0x37U));
    CHECK(logged("REQUEST SEED negative response: NRC 37"));
    CHECK(security() == SEC_LOCKED);
    run(10000U);
    type("SECURE\r", 50U);
    CHECK(security() == SEC_UNLOCKED);
    type("SECURE\r", 300U); /* Already unlocked. */
    CHECK(negative_on_wire(1U, 0x27U, 0x22U));
    type("WRITE LEFT\r", 300U); /* Positive answers are not affected. */
    CHECK(logged("WRITE F002 accepted"));
}

/* Two refused requests at once: the second 7F cannot be sent and must not be
 * reported as sent. */
static void test_ext_nrc_while_busy(void)
{
    const can_frame_t wrong_did = {.id = 0x712U, .dlc = 8U, .data = {0x03, 0x22, 0x12, 0x34}};

    boot_quiet();
    nrc_on();
    clear_log();
    inject(CAN_PORT_NODE2, wrong_did);
    inject(CAN_PORT_NODE2, wrong_did);
    run(50U);
    CHECK(count("refused: DID not supported (NRC 31)") == 2U);
    CHECK(count("negative response 7F 22 31 sent") == 1U);
    CHECK(count("response lost") == 1U);
}

/* ---------- Terminal over the ST-Link (RTT) ---------- */

/* Everything the firmware put into the RTT up buffer, as the PC would read it. */
static const char *rtt_text(void)
{
    static char text[RTT_TERM_UP_SIZE + 1U];
    rtt_term_buffer_t *up = &rtt_term_block()->up;
    size_t n = 0U;

    while (up->read_offset != up->write_offset) {
        text[n] = (char)up->buffer[up->read_offset];
        n++;
        up->read_offset = (up->read_offset + 1U) % up->size;
    }
    text[n] = '\0';
    return text;
}

static void rtt_type(const char *text)
{
    rtt_term_buffer_t *down = &rtt_term_block()->down;

    for (size_t i = 0U; text[i] != '\0'; i++) {
        down->buffer[down->write_offset] = (uint8_t)text[i];
        down->write_offset = (down->write_offset + 1U) % down->size;
    }
}

static void test_rtt_gets_the_same_log(void)
{
    boot(true);
    CHECK(strstr(rtt_text(), "[BOOT] Lab4 UDS/CanTp") != NULL);
    type("AUTO OFF\r", 5U);
    CHECK(strstr(rtt_text(), "AUTO OFF\r\n") != NULL); /* The echo of the command, too. */
}

static void test_command_typed_over_rtt(void)
{
    const char *text;

    boot_quiet();
    (void)rtt_text();
    rtt_type("READ F001\r");
    run(50U);
    text = rtt_text();
    CHECK(strstr(text, "READ F001") != NULL);
    CHECK(strstr(text, "[RSP] F001 raw=2080") != NULL);
    CHECK(logged("[RSP] F001 raw=2080")); /* The UART log is unchanged. */
    type("STATUS\r", 5U);
    CHECK(logged("RTT lost=0"));
}

/* The longest Single Frame carries 7 bytes; from 8 bytes on, FF + CF are needed. */
static void test_ext_sf_ff_boundary(void)
{
    static const uint8_t sf7[8] = {0x07U, 0x22U, 1U, 2U, 3U, 4U, 5U, 6U};
    static const uint8_t ff8[8] = {0x10U, 0x08U, 0x22U, 1U, 2U, 3U, 4U, 5U};

    boot_quiet();
    nrc_on(); /* The ECU answers 7F 22 13, so every case ends without a timeout. */
    type("RAW 22 01 02 03 04 05 06\r", 300U);
    CHECK(wire_is(0U, 0x712U, sf7));
    CHECK(logged("SF len=7"));
    CHECK(sim.wire_count == 2U); /* SF, 7F. */
    CHECK(negative_on_wire(1U, 0x22U, 0x13U));
    type("RAW 22 01 02 03 04 05 06 07\r", 300U);
    CHECK(wire_is(0U, 0x712U, ff8));
    CHECK(logged("FF len=8 got=6/8"));
    CHECK(logged("reassembled len=8"));
    CHECK(sim.wire_count == 4U); /* FF, FC, CF, 7F. */
    type("RAW 22 01 02 03 04 05 06 07 08 09 0A 0B 0C\r", 300U);
    CHECK(sim.wire_count == 4U); /* 13 bytes: 6 in the FF, 7 in one CF. */
    type("RAW 22 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D\r", 300U);
    CHECK(sim.wire_count == 5U); /* 14 bytes: a second CF. */
    CHECK(logged("reassembled len=14"));
    CHECK(!logged("TIMEOUT"));
}

int main(int argc, char **argv)
{
    if ((argc > 1) && (strcmp(argv[1], "demo") == 0)) {
        print_demo();
        return EXIT_SUCCESS;
    }
    test_t1_boot();
    test_t2_read_f001();
    test_t2_periodic_read();
    test_t3_unknown_did_and_wrong_length();
    test_t4_write_while_locked();
    test_t5_secure();
    test_t6_write_while_unlocked();
    test_t7_wrong_key();
    test_t8_transport_faults();
    test_t9_reset_locks();
    test_broken_bus_is_not_a_service_timeout();
    test_failed_abort_is_retried();
    test_lost_response_is_a_service_timeout();
    test_foreign_frames_are_rejected();
    test_negative_and_wrong_responses();
    test_bus_off_is_reported_and_bounded();
    test_stopped_node();
    test_local_commands();
    test_pasted_commands_run_in_order();
    test_echo_and_long_lines();
    test_longest_request();
    test_adc_not_configured();
    test_adc_value_for_the_display();
    test_progress_for_the_display();
    test_bad_arguments();
    test_ext_nrc_is_off_by_default();
    test_ext_nrc_for_wrong_requests();
    test_ext_nrc_for_security();
    test_ext_nrc_while_busy();
    test_ext_sf_ff_boundary();
    test_rtt_gets_the_same_log();
    test_command_typed_over_rtt();
    return check_report();
}
