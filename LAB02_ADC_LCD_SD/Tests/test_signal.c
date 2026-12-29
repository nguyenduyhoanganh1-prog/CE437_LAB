/**
 * @file  test_signal.c
 * @brief Host tests of the queue, the filter, the levels, the CSV line and perf.
 */
#include <string.h>

#include "check.h"
#include "perf.h"
#include "record.h"
#include "sample_queue.h"
#include "signal_filter.h"

static void test_queue(void)
{
    uint16_t samples[SAMPLE_BLOCK_FRAMES * SAMPLE_CHANNELS];
    sample_block_t block;

    sample_queue_init();
    CHECK(!sample_queue_pop(&block));
    for (uint16_t i = 0U; i < 16U; i++) {
        samples[i] = i;
    }
    for (uint32_t i = 1U; i <= 6U; i++) { /* Two more than fit. */
        CHECK(sample_queue_push(samples, i * 160U) == (i <= SAMPLE_QUEUE_BLOCKS));
    }
    CHECK(sample_queue_dropped() == 2U);
    CHECK(sample_queue_high_water() == 4U);
    for (uint32_t i = 1U; i <= 4U; i++) {
        CHECK(sample_queue_pop(&block));
        CHECK(block.sequence == i);
        CHECK(block.t_ms == (i * 160U));
        CHECK((block.frame[7][0] == 14U) && (block.frame[7][1] == 15U));
    }
    CHECK(!sample_queue_pop(&block));
    CHECK(sample_queue_push(samples, 0U)); /* The gap is visible in the sequence. */
    CHECK(sample_queue_pop(&block) && (block.sequence == 7U));
    CHECK(!sample_queue_push(NULL, 0U));
    CHECK(!sample_queue_pop(NULL));
    for (uint32_t i = 0U; i < 1000U; i++) { /* Many rounds through the ring. */
        CHECK(sample_queue_push(samples, i) && sample_queue_pop(&block) && (block.t_ms == i));
    }
}

static void test_average(void)
{
    signal_history_t history;

    signal_history_reset(&history);
    CHECK(signal_average(&history, 8U) == 0U);
    signal_history_add(&history, 100U);
    CHECK(signal_average(&history, 8U) == 100U); /* Only one sample yet. */
    signal_history_add(&history, 201U);
    CHECK(signal_average(&history, 8U) == 151U); /* 150.5 is rounded up. */
    for (uint32_t i = 0U; i < 40U; i++) {
        signal_history_add(&history, 1000U);
    }
    for (uint32_t i = 1U; i <= 8U; i++) { /* Step response: a ramp of 8 samples. */
        signal_history_add(&history, 2000U);
        CHECK(signal_average(&history, 8U) == (1000U + (125U * i)));
    }
    CHECK(signal_average(&history, 4U) == 2000U);
    CHECK(signal_average(&history, 16U) == 1500U);
    CHECK(signal_average(&history, 0U) == 0U);
    CHECK(signal_average(&history, 17U) == 0U);
    CHECK(signal_average(NULL, 8U) == 0U);
    signal_history_add(NULL, 1U);
    signal_history_reset(NULL);
}

static void test_millivolts(void)
{
    CHECK(signal_to_millivolts(0U) == 0U);
    CHECK(signal_to_millivolts(4095U) == 3300U);
    CHECK(signal_to_millivolts(2037U) == 1642U); /* 1641.5 */
    CHECK(signal_to_millivolts(814U) == 656U);   /* As in the lab sheet. */
}

static void test_levels(void)
{
    CHECK(signal_rate(SIGNAL_OK, 499U, 0U) == SIGNAL_LOW);
    CHECK(signal_rate(SIGNAL_LOW, 500U, 0U) == SIGNAL_OK);
    CHECK(signal_rate(SIGNAL_HIGH, 2800U, 0U) == SIGNAL_OK);
    CHECK(signal_rate(SIGNAL_OK, 2801U, 0U) == SIGNAL_HIGH);
    /* 50 mV of hysteresis. */
    CHECK(signal_rate(SIGNAL_OK, 500U, 50U) == SIGNAL_OK);
    CHECK(signal_rate(SIGNAL_LOW, 549U, 50U) == SIGNAL_LOW);
    CHECK(signal_rate(SIGNAL_LOW, 550U, 50U) == SIGNAL_OK);
    CHECK(signal_rate(SIGNAL_HIGH, 2751U, 50U) == SIGNAL_HIGH);
    CHECK(signal_rate(SIGNAL_HIGH, 2750U, 50U) == SIGNAL_OK);
    CHECK(signal_rate(SIGNAL_LOW, 3300U, 50U) == SIGNAL_HIGH);
    CHECK(signal_rate(SIGNAL_HIGH, 0U, 50U) == SIGNAL_LOW);
    CHECK(strcmp(signal_level_name(SIGNAL_LOW), "LOW") == 0);
    CHECK(strcmp(signal_level_name((signal_level_t)9), "?") == 0);
}

static void test_csv(void)
{
    const record_t record = {1200U, {{2048U, 2037U, 1641U, SIGNAL_OK}, {820U, 814U, 656U, SIGNAL_LOW}}};
    const record_t longest = {UINT32_MAX, {{4095U, 4095U, 3300U, SIGNAL_HIGH}, {4095U, 4095U, 3300U, SIGNAL_HIGH}}};
    char line[RECORD_CSV_LINE_MAX];

    CHECK(record_to_csv(&record, line, sizeof(line)) == strlen("1200,2048,2037,1641,OK,820,814,656,LOW\r\n"));
    CHECK(strcmp(line, "1200,2048,2037,1641,OK,820,814,656,LOW\r\n") == 0);
    CHECK(record_to_csv(&longest, line, sizeof(line)) > 0U);
    CHECK(record_to_csv(&record, line, 10U) == 0U);
    CHECK(record_to_csv(NULL, line, sizeof(line)) == 0U);
}

static void test_perf(void)
{
    perf_clear();
    CHECK(perf_get(PERF_SYNC).average == 0U);
    perf_add(PERF_SYNC, 100U);
    perf_add(PERF_SYNC, 300U);
    CHECK(perf_get(PERF_SYNC).count == 2U);
    CHECK(perf_get(PERF_SYNC).average == 200U);
    CHECK(perf_get(PERF_SYNC).max == 300U);
    perf_add(PERF_COUNT, 1U);
    CHECK(perf_get(PERF_COUNT).count == 0U);
    CHECK(strcmp(perf_name(PERF_SYNC), "f_sync") == 0);
    CHECK(strcmp(perf_name(PERF_COUNT), "?") == 0);
}

int main(void)
{
    test_queue();
    test_average();
    test_millivolts();
    test_levels();
    test_csv();
    test_perf();
    return check_report();
}
