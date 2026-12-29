/**
 * @file  rtt_term.c
 * @brief Terminal over the debug probe (SEGGER RTT layout).
 *
 * Only the main loop calls this module, so no critical section is needed: the
 * other party is the debug probe, which reads and writes the RAM directly.
 */
#include "rtt_term.h"

#include <stdbool.h>
#include <string.h>

static const char s_id[] = "SEGGER RTT";
static const char s_name[] = "Terminal";

_Static_assert(sizeof(s_id) <= RTT_TERM_ID_SIZE, "ID does not fit");
#if UINTPTR_MAX == 0xFFFFFFFFU
_Static_assert(sizeof(rtt_term_buffer_t) == 24U, "Not the SEGGER RTT layout");
_Static_assert(sizeof(rtt_term_block_t) == 72U, "Not the SEGGER RTT layout");
#endif

/* Keeps the compiler from moving the data copy after the offset update the
 * probe relies on. The Cortex-M4 has one core and no data cache. */
#if defined(__arm__)
#define RTT_BARRIER() __asm volatile("dmb" ::: "memory")
#else
#define RTT_BARRIER() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif

/* First section of the RAM, not cleared at start-up; see the linker scripts. */
#if defined(__arm__)
#define RTT_SECTION __attribute__((section(".rtt_term")))
#else
#define RTT_SECTION
#endif

static RTT_SECTION rtt_term_block_t s_block;
static RTT_SECTION uint8_t s_up[RTT_TERM_UP_SIZE];
static RTT_SECTION uint8_t s_down[RTT_TERM_DOWN_SIZE];
static uint32_t s_dropped;

/* Left by the program that ran before this one? After power-on the RAM is random. */
static bool block_is_usable(void)
{
    return (memcmp(s_block.id, s_id, sizeof(s_id)) == 0) && (s_block.up_count == 1) &&
           (s_block.down_count == 1) && (s_block.up.buffer == s_up) &&
           (s_block.down.buffer == s_down) && (s_block.up.size == RTT_TERM_UP_SIZE) &&
           (s_block.down.size == RTT_TERM_DOWN_SIZE) &&
           (s_block.up.write_offset < RTT_TERM_UP_SIZE) &&
           (s_block.up.read_offset < RTT_TERM_UP_SIZE) &&
           (s_block.down.write_offset < RTT_TERM_DOWN_SIZE) &&
           (s_block.down.read_offset < RTT_TERM_DOWN_SIZE);
}

void rtt_term_init(void)
{
    if (block_is_usable()) {
        s_block.up.name = s_name; /* The old text lies in the other program. */
        s_block.down.name = s_name;
        s_dropped = 0U;
        return;
    }
    (void)memset(&s_block, 0, sizeof(s_block));
    s_dropped = 0U;
    s_block.up_count = 1;
    s_block.down_count = 1;
    s_block.up = (rtt_term_buffer_t){.name = s_name, .buffer = s_up, .size = sizeof(s_up)};
    s_block.down = (rtt_term_buffer_t){.name = s_name, .buffer = s_down, .size = sizeof(s_down)};
    RTT_BARRIER();
    /* Last, so the probe never finds a half-built block. Copied from flash, so
     * no other RAM location holds the ID that OpenOCD searches for. */
    (void)memcpy(s_block.id, s_id, sizeof(s_id));
    RTT_BARRIER();
}

/* Room left in the up buffer; one byte always stays free (full != empty). */
static uint32_t up_free(uint32_t write_offset, uint32_t read_offset)
{
    if (read_offset > write_offset) {
        return read_offset - write_offset - 1U;
    }
    return RTT_TERM_UP_SIZE - (write_offset - read_offset) - 1U;
}

app_error_t rtt_term_write(const char *text, size_t length)
{
    const uint32_t write_offset = s_block.up.write_offset;
    const uint32_t read_offset = s_block.up.read_offset; /* Set by the PC. */
    uint32_t first;

    if ((text == NULL) || (length == 0U)) {
        return APP_ERR_PARAM;
    }
    if (s_block.up.size != RTT_TERM_UP_SIZE) {
        return APP_ERR_STATE;
    }
    if ((read_offset >= RTT_TERM_UP_SIZE) || (write_offset >= RTT_TERM_UP_SIZE) ||
        (length > up_free(write_offset, read_offset))) {
        s_dropped++;
        return APP_ERR_FULL;
    }

    first = RTT_TERM_UP_SIZE - write_offset;
    if (first > length) {
        first = (uint32_t)length;
    }
    (void)memcpy(&s_up[write_offset], text, first);
    (void)memcpy(s_up, &text[first], length - first);
    RTT_BARRIER();
    s_block.up.write_offset = (uint32_t)((write_offset + length) % RTT_TERM_UP_SIZE);
    return APP_OK;
}

app_error_t rtt_term_read(uint8_t *byte)
{
    const uint32_t write_offset = s_block.down.write_offset; /* Set by the PC. */
    const uint32_t read_offset = s_block.down.read_offset;

    if (byte == NULL) {
        return APP_ERR_PARAM;
    }
    if ((write_offset >= RTT_TERM_DOWN_SIZE) || (read_offset >= RTT_TERM_DOWN_SIZE) ||
        (write_offset == read_offset)) {
        return APP_ERR_EMPTY;
    }
    RTT_BARRIER();
    *byte = s_down[read_offset];
    s_block.down.read_offset = (read_offset + 1U) % RTT_TERM_DOWN_SIZE;
    return APP_OK;
}

uint32_t rtt_term_dropped(void)
{
    return s_dropped;
}

rtt_term_block_t *rtt_term_block(void)
{
    return &s_block;
}
