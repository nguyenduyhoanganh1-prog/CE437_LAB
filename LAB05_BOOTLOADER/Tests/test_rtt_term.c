/**
 * @file  test_rtt_term.c
 * @brief Host tests for rtt_term. The test plays the part of OpenOCD.
 *
 * NOT part of the firmware build. Run with: sh Tests/run_tests.sh
 */
#include <string.h>

#include "check.h"
#include "rtt_term.h"

/* ---------- The PC side, as OpenOCD does it ---------- */

static size_t host_read(char *out, size_t max)
{
    rtt_term_buffer_t *up = &rtt_term_block()->up;
    size_t n = 0U;

    while ((up->read_offset != up->write_offset) && (n < max)) {
        out[n] = (char)up->buffer[up->read_offset];
        n++;
        up->read_offset = (up->read_offset + 1U) % up->size;
    }
    return n;
}

static void host_type(const char *text)
{
    rtt_term_buffer_t *down = &rtt_term_block()->down;

    for (size_t i = 0U; text[i] != '\0'; i++) {
        down->buffer[down->write_offset] = (uint8_t)text[i];
        down->write_offset = (down->write_offset + 1U) % down->size;
    }
}

/* ---------- Tests ---------- */

static void test_write_before_init_is_refused(void)
{
    CHECK(rtt_term_write("x", 1U) == APP_ERR_STATE);
}

/* After power-on the RAM is random, so rtt_term_init() must build a new block. */
static void power_on(void)
{
    memset(rtt_term_block(), 0xA5, sizeof(rtt_term_block_t));
    rtt_term_init();
}

/* The application starts after the boot manager and finds its block. */
static void test_second_program_keeps_unread_text(void)
{
    char out[16] = {0};
    uint8_t byte = 0U;

    power_on();
    CHECK(rtt_term_write("boot", 4U) == APP_OK);
    host_type("H");
    rtt_term_init();
    CHECK(rtt_term_write("app", 3U) == APP_OK);
    CHECK((host_read(out, sizeof(out)) == 7U) && (memcmp(out, "bootapp", 7U) == 0));
    CHECK((rtt_term_read(&byte) == APP_OK) && (byte == 'H'));
}

static void test_control_block_layout(void)
{
    const rtt_term_block_t *block = rtt_term_block();

    power_on();
    CHECK(strcmp(block->id, "SEGGER RTT") == 0);
    CHECK((block->up_count == 1) && (block->down_count == 1));
    CHECK((block->up.size == RTT_TERM_UP_SIZE) && (block->down.size == RTT_TERM_DOWN_SIZE));
    CHECK((block->up.write_offset == 0U) && (block->up.read_offset == 0U));
    CHECK((block->down.write_offset == 0U) && (block->down.read_offset == 0U));
    CHECK((block->up.flags == 0U) && (block->down.flags == 0U));
    CHECK((block->up.buffer != NULL) && (block->down.buffer != NULL));
    CHECK(strcmp(block->up.name, "Terminal") == 0);
}

static void test_text_reaches_the_pc(void)
{
    char out[32] = {0};

    power_on();
    CHECK(rtt_term_write("READ F001\r\n", 11U) == APP_OK);
    CHECK(host_read(out, sizeof(out)) == 11U);
    CHECK(memcmp(out, "READ F001\r\n", 11U) == 0);
    CHECK(host_read(out, sizeof(out)) == 0U);
}

static void test_wrap_around_keeps_the_order(void)
{
    static char text[3000];
    static char out[3000];

    power_on();
    for (size_t i = 0U; i < sizeof(text); i++) {
        text[i] = (char)('A' + (i % 26U));
    }
    CHECK(rtt_term_write(text, sizeof(text)) == APP_OK);
    CHECK(host_read(out, sizeof(out)) == sizeof(text));
    CHECK(rtt_term_write(text, sizeof(text)) == APP_OK); /* Crosses the end of the buffer. */
    CHECK(rtt_term_block()->up.write_offset < 3000U);
    CHECK(host_read(out, sizeof(out)) == sizeof(text));
    CHECK(memcmp(out, text, sizeof(text)) == 0);
}

static void test_full_buffer_drops_whole_lines(void)
{
    static char text[RTT_TERM_UP_SIZE];
    char out[8];

    power_on();
    CHECK(rtt_term_dropped() == 0U);
    memset(text, 'x', sizeof(text));
    CHECK(rtt_term_write(text, RTT_TERM_UP_SIZE) == APP_ERR_FULL); /* One byte stays free. */
    CHECK(rtt_term_block()->up.write_offset == 0U);                /* All or nothing. */
    CHECK(rtt_term_dropped() == 1U);
    CHECK(rtt_term_write(text, RTT_TERM_UP_SIZE - 1U) == APP_OK);
    CHECK(rtt_term_write("y", 1U) == APP_ERR_FULL);
    CHECK(host_read(out, 1U) == 1U); /* The PC makes room. */
    CHECK(rtt_term_write("y", 1U) == APP_OK);
}

static void test_commands_come_from_the_pc(void)
{
    uint8_t byte = 0U;

    power_on();
    CHECK(rtt_term_read(&byte) == APP_ERR_EMPTY);
    host_type("AB\r");
    CHECK((rtt_term_read(&byte) == APP_OK) && (byte == 'A'));
    CHECK((rtt_term_read(&byte) == APP_OK) && (byte == 'B'));
    CHECK((rtt_term_read(&byte) == APP_OK) && (byte == '\r'));
    CHECK(rtt_term_read(&byte) == APP_ERR_EMPTY);
    for (uint32_t i = 0U; i < (3U * RTT_TERM_DOWN_SIZE); i++) { /* Wraps several times. */
        host_type("z");
        CHECK((rtt_term_read(&byte) == APP_OK) && (byte == 'z'));
    }
}

/* The offsets come from the PC: a broken value must not reach outside the buffers. */
static void test_bad_offsets_from_the_pc(void)
{
    rtt_term_block_t *block = rtt_term_block();
    uint8_t byte = 0U;

    power_on();
    block->up.read_offset = RTT_TERM_UP_SIZE + 5U;
    CHECK(rtt_term_write("x", 1U) == APP_ERR_FULL);
    block->down.write_offset = RTT_TERM_DOWN_SIZE;
    CHECK(rtt_term_read(&byte) == APP_ERR_EMPTY);
    rtt_term_init(); /* A restart repairs everything. */
    CHECK(rtt_term_write("x", 1U) == APP_OK);
    CHECK(rtt_term_dropped() == 0U);
}

static void test_bad_arguments(void)
{
    uint8_t byte;

    power_on();
    CHECK(rtt_term_write(NULL, 1U) == APP_ERR_PARAM);
    CHECK(rtt_term_write("x", 0U) == APP_ERR_PARAM);
    CHECK(rtt_term_read(NULL) == APP_ERR_PARAM);
    (void)byte;
}

int main(void)
{
    test_write_before_init_is_refused();
    test_control_block_layout();
    test_second_program_keeps_unread_text();
    test_text_reaches_the_pc();
    test_wrap_around_keeps_the_order();
    test_full_buffer_drops_whole_lines();
    test_commands_come_from_the_pc();
    test_bad_offsets_from_the_pc();
    test_bad_arguments();
    return check_report();
}
