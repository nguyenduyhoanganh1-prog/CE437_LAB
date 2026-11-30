/**
 * @file  test_can_guard.c
 * @brief Host (PC) unit tests for can_guard and can_trace with a fake can_port.
 *
 * This file is NOT part of the firmware build. Run from the project root:
 *
 *   gcc -std=c11 -Wall -Wextra -Werror -ICore/Inc Tests/test_can_guard.c Core/Src/can_guard.c Core/Src/can_trace.c Core/Src/app_timing.c -o Tests/test_can_guard.exe
 *   Tests/test_can_guard.exe
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "can_guard.h"
#include "can_trace.h"

static uint32_t s_checks;
static uint32_t s_failures;

#define CHECK(cond)                                                     \
    do {                                                                \
        s_checks++;                                                     \
        if (!(cond)) {                                                  \
            s_failures++;                                               \
            printf("  FAIL %s:%d  %s\n", __func__, __LINE__, #cond);    \
        }                                                               \
    } while (0)

static struct {
    can_port_stats_t stats[CAN_PORT_NODE_COUNT];
    uint32_t recover_calls[CAN_PORT_NODE_COUNT];
    uint32_t recover_at[CAN_PORT_NODE_COUNT][16];
    bool recover_heals;
} fake;

static uint32_t s_now;

app_error_t can_port_get_stats(can_port_node_t node, can_port_stats_t *stats)
{
    *stats = fake.stats[node];
    return APP_OK;
}

app_error_t can_port_recover(can_port_node_t node)
{
    if (fake.recover_calls[node] < 16U) {
        fake.recover_at[node][fake.recover_calls[node]] = s_now;
    }
    fake.recover_calls[node]++;
    if (fake.recover_heals) {
        fake.stats[node].bus_off = false;
        fake.stats[node].started = true;
    }
    return fake.recover_heals ? APP_OK : APP_ERR_HAL;
}

static void setup(void)
{
    memset(&fake, 0, sizeof(fake));
    fake.stats[0].started = true;
    fake.stats[1].started = true;
    s_now = 1000U;
    can_guard_init(s_now);
}

static void run(uint32_t ms)
{
    for (uint32_t i = 0U; i < ms; i++) {
        s_now++;
        can_guard_process(s_now);
    }
}

static can_guard_status_t status_of(can_port_node_t node)
{
    can_guard_status_t status;

    memset(&status, 0xFF, sizeof(status));
    CHECK(can_guard_get_status(node, &status) == APP_OK);
    return status;
}

/* ---------- can_guard ---------- */

static void test_healthy_bus_is_left_alone(void)
{
    setup();
    run(20000U);
    CHECK((fake.recover_calls[0] == 0U) && (fake.recover_calls[1] == 0U));
    CHECK(status_of(CAN_PORT_NODE1).state == CAN_GUARD_OK);
}

static void test_bus_off_is_recovered_after_the_first_delay(void)
{
    uint32_t start;

    setup();
    run(500U);
    fake.recover_heals = true;
    fake.stats[1].bus_off = true;
    start = s_now;
    run(90U);
    CHECK(fake.recover_calls[1] == 0U);
    CHECK(status_of(CAN_PORT_NODE2).state == CAN_GUARD_WAITING);
    run(100U);
    CHECK(fake.recover_calls[1] == 1U);
    CHECK((fake.recover_at[1][0] - start) >= CAN_GUARD_FIRST_DELAY_MS);
    CHECK(status_of(CAN_PORT_NODE2).state == CAN_GUARD_OK);
    CHECK(status_of(CAN_PORT_NODE2).recoveries == 1U);
    CHECK(fake.recover_calls[0] == 0U); /* The healthy node is not touched. */
}

static void test_permanent_fault_gives_up_with_growing_delays(void)
{
    setup();
    fake.stats[0].bus_off = true;
    run(60000U);
    CHECK(fake.recover_calls[0] == CAN_GUARD_MAX_ATTEMPTS);
    for (uint32_t i = 1U; i < CAN_GUARD_MAX_ATTEMPTS; i++) {
        const uint32_t gap = fake.recover_at[0][i] - fake.recover_at[0][i - 1U];

        CHECK(gap >= (CAN_GUARD_FIRST_DELAY_MS << i));
        CHECK(gap <= ((CAN_GUARD_FIRST_DELAY_MS << i) + 20U));
    }
    CHECK(status_of(CAN_PORT_NODE1).state == CAN_GUARD_GAVE_UP);
    run(60000U);
    CHECK(fake.recover_calls[0] == CAN_GUARD_MAX_ATTEMPTS); /* No endless loop. */
}

static void test_flapping_bus_also_gives_up(void)
{
    setup();
    fake.recover_heals = true;
    for (uint32_t i = 0U; i < 100U; i++) { /* Comes back, fails again at once. */
        fake.stats[0].bus_off = true;
        run(1000U);
    }
    CHECK(fake.recover_calls[0] <= CAN_GUARD_MAX_ATTEMPTS);
    CHECK(status_of(CAN_PORT_NODE1).state == CAN_GUARD_GAVE_UP);
}

static void test_stable_operation_clears_the_attempts(void)
{
    setup();
    fake.recover_heals = true;
    for (uint32_t i = 0U; i < 20U; i++) { /* Twenty separate incidents. */
        fake.stats[0].bus_off = true;
        run(200U);
        CHECK(status_of(CAN_PORT_NODE1).state == CAN_GUARD_OK);
        run(CAN_GUARD_STABLE_MS + 50U);
        CHECK(status_of(CAN_PORT_NODE1).attempts == 0U);
    }
    CHECK(status_of(CAN_PORT_NODE1).recoveries == 20U);
}

static void test_node_that_never_started_is_retried(void)
{
    setup();
    fake.stats[1].started = false;
    fake.recover_heals = true;
    run(300U);
    CHECK(fake.recover_calls[1] == 1U);
    CHECK(status_of(CAN_PORT_NODE2).state == CAN_GUARD_OK);
}

static void test_restart_after_giving_up(void)
{
    setup();
    fake.stats[0].bus_off = true;
    run(60000U);
    CHECK(status_of(CAN_PORT_NODE1).state == CAN_GUARD_GAVE_UP);
    fake.recover_heals = true;
    can_guard_restart();
    run(300U);
    CHECK(status_of(CAN_PORT_NODE1).state == CAN_GUARD_OK);
    CHECK(status_of(CAN_PORT_NODE1).attempts == 1U);
}

static void test_guard_survives_tick_wrap(void)
{
    setup();
    s_now = 0xFFFFFFD0U;
    can_guard_init(s_now);
    fake.recover_heals = true;
    fake.stats[0].bus_off = true;
    run(90U);
    CHECK(fake.recover_calls[0] == 0U);
    run(100U);
    CHECK(fake.recover_calls[0] == 1U);
}

static void test_guard_rejects_bad_arguments(void)
{
    can_guard_status_t status;

    CHECK(can_guard_get_status(CAN_PORT_NODE_COUNT, &status) == APP_ERR_PARAM);
    CHECK(can_guard_get_status(CAN_PORT_NODE1, NULL) == APP_ERR_PARAM);
}

/* ---------- can_trace ---------- */

static void record(can_port_node_t node, uint16_t id, uint32_t time_us)
{
    can_frame_t frame = {.id = id, .dlc = 8U, .data = {1, 2, 3}, .timestamp = time_us * 168U};

    can_trace_record(node, &frame);
}

static can_trace_entry_t next(void)
{
    can_trace_entry_t entry;

    memset(&entry, 0xFF, sizeof(entry));
    CHECK(can_trace_peek(&entry) == APP_OK);
    can_trace_discard();
    return entry;
}

static void test_trace_is_off_by_default_and_keeps_order(void)
{
    can_trace_entry_t e;

    CHECK(can_trace_init(168U) == APP_OK);
    CHECK(!can_trace_is_enabled());
    record(CAN_PORT_NODE1, 0x0A2U, 5U);
    CHECK(can_trace_peek(&e) == APP_ERR_EMPTY);

    can_trace_enable(true);
    record(CAN_PORT_NODE1, 0x0A2U, 1000U);
    record(CAN_PORT_NODE2, 0x012U, 1300U);
    record(CAN_PORT_NODE1, 0x0A2U, 21010U);
    record(CAN_PORT_NODE2, 0x012U, 51300U);
    e = next();
    CHECK((e.time_us == 0U) && (e.delta_us == 0U) && (e.frame.id == 0x0A2U));
    CHECK((e.node == CAN_PORT_NODE1) && (e.frame.data[2] == 3U));
    e = next();
    CHECK((e.time_us == 300U) && (e.delta_us == 0U) && (e.node == CAN_PORT_NODE2));
    e = next();
    CHECK((e.time_us == 20010U) && (e.delta_us == 20010U));
    e = next();
    CHECK((e.time_us == 50300U) && (e.delta_us == 50000U));
    CHECK(can_trace_peek(&e) == APP_ERR_EMPTY);
    can_trace_discard(); /* Nothing to remove: must not underflow. */
    CHECK(can_trace_peek(&e) == APP_ERR_EMPTY);
}

static void test_trace_time_continues_past_counter_wrap(void)
{
    can_trace_entry_t e;
    uint32_t cycles = 0xF0000000U;

    CHECK(can_trace_init(168U) == APP_OK);
    can_trace_enable(true);
    for (uint32_t i = 0U; i < 3000U; i++) { /* 60 s: the counter wraps twice. */
        can_frame_t frame = {.id = 0x0A2U, .dlc = 8U, .data = {0}, .timestamp = cycles};

        can_trace_record(CAN_PORT_NODE1, &frame);
        e = next();
        CHECK(e.time_us == (i * 20000U));
        cycles += 20000U * 168U;
    }
}

static void test_trace_counts_what_does_not_fit(void)
{
    CHECK(can_trace_init(168U) == APP_OK);
    can_trace_enable(true);
    for (uint32_t i = 0U; i < (CAN_TRACE_CAPACITY + 7U); i++) {
        record(CAN_PORT_NODE1, 0x0A2U, i * 1000U);
    }
    CHECK(can_trace_dropped() == 7U);
    for (uint32_t i = 0U; i < CAN_TRACE_CAPACITY; i++) {
        CHECK(next().time_us == (i * 1000U));
    }
}

static void test_trace_disable_keeps_entries_and_enable_clears(void)
{
    can_trace_entry_t e;

    CHECK(can_trace_init(168U) == APP_OK);
    can_trace_enable(true);
    record(CAN_PORT_NODE1, 0x0A2U, 1U);
    can_trace_enable(false);
    record(CAN_PORT_NODE1, 0x0A2U, 2U);
    CHECK(can_trace_peek(&e) == APP_OK);
    can_trace_discard();
    CHECK(can_trace_peek(&e) == APP_ERR_EMPTY);
    can_trace_enable(true);
    record(CAN_PORT_NODE2, 0x012U, 500U);
    CHECK(next().time_us == 0U);
    record(CAN_PORT_NODE2, 0x012U, 600U);
    can_trace_enable(true);
    CHECK(can_trace_peek(&e) == APP_ERR_EMPTY);
}

static void test_trace_rejects_bad_arguments(void)
{
    can_frame_t frame = {0};

    CHECK(can_trace_init(0U) == APP_ERR_PARAM);
    CHECK(can_trace_init(168U) == APP_OK);
    can_trace_enable(true);
    can_trace_record(CAN_PORT_NODE_COUNT, &frame);
    can_trace_record(CAN_PORT_NODE1, NULL);
    CHECK(can_trace_peek(NULL) == APP_ERR_PARAM);
    CHECK(can_trace_dropped() == 0U);
}

int main(void)
{
    test_healthy_bus_is_left_alone();
    test_bus_off_is_recovered_after_the_first_delay();
    test_permanent_fault_gives_up_with_growing_delays();
    test_flapping_bus_also_gives_up();
    test_stable_operation_clears_the_attempts();
    test_node_that_never_started_is_retried();
    test_restart_after_giving_up();
    test_guard_survives_tick_wrap();
    test_guard_rejects_bad_arguments();
    test_trace_is_off_by_default_and_keeps_order();
    test_trace_time_continues_past_counter_wrap();
    test_trace_counts_what_does_not_fit();
    test_trace_disable_keeps_entries_and_enable_clears();
    test_trace_rejects_bad_arguments();

    printf("%lu checks, %lu failures\n", (unsigned long)s_checks, (unsigned long)s_failures);
    return (s_failures == 0U) ? 0 : 1;
}
