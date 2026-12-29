/**
 * @file  diag_log.c
 * @brief UART log lines with a millisecond time stamp.
 */
#include "diag_log.h"

#include <stdarg.h>
#include <stdio.h>

#include "rtt_term.h"
#include "uart_port.h"

#define LINE_SIZE     (192U)
#define LINE_END_SIZE (2U) /* CR, LF. */
#define HEX_CHARS     (3U) /* "AA " */
#define NIBBLE_BITS   (4U)
#define NIBBLE_MASK   (0x0FU)

static uint32_t s_now_ms;
static uint32_t s_dropped;
static bool s_detail = true;

/* Characters really stored by snprintf, which returns the wanted length. */
static size_t stored(int written, size_t size)
{
    if (written < 0) {
        return 0U;
    }
    return ((size_t)written < size) ? (size_t)written : (size - 1U);
}

static void write_line(const char *tag, const char *format, va_list arguments)
{
    char line[LINE_SIZE + LINE_END_SIZE];
    size_t length = stored(
        snprintf(line, LINE_SIZE, "%8lu [%s] ", (unsigned long)s_now_ms, tag), LINE_SIZE);

    length += stored(vsnprintf(&line[length], LINE_SIZE - length, format, arguments),
                     LINE_SIZE - length);
    line[length] = '\r';
    line[length + 1U] = '\n';

    if (uart_port_write(line, length + LINE_END_SIZE) != APP_OK) {
        s_dropped++;
    }
    /* Same line for the terminal over the ST-Link; rtt_term counts its own losses. */
    (void)rtt_term_write(line, length + LINE_END_SIZE);
}

void diag_log_set_time(uint32_t now_ms)
{
    s_now_ms = now_ms;
}

void diag_log_set_detail(bool on)
{
    s_detail = on;
}

void diag_log(const char *tag, const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    write_line(tag, format, arguments);
    va_end(arguments);
}

void diag_log_detail(const char *tag, const char *format, ...)
{
    va_list arguments;

    if (!s_detail) {
        return;
    }
    va_start(arguments, format);
    write_line(tag, format, arguments);
    va_end(arguments);
}

uint32_t diag_log_dropped(void)
{
    return s_dropped;
}

const char *diag_log_hex(char *text, size_t size, const uint8_t *bytes, size_t length)
{
    static const char digits[] = "0123456789ABCDEF";
    size_t used = 0U;

    if ((text == NULL) || (size == 0U)) {
        return "";
    }
    for (size_t i = 0U; (i < length) && ((used + HEX_CHARS) <= size); i++) {
        text[used] = digits[bytes[i] >> NIBBLE_BITS];
        text[used + 1U] = digits[bytes[i] & NIBBLE_MASK];
        text[used + 2U] = ' ';
        used += HEX_CHARS;
    }
    text[(used > 0U) ? (used - 1U) : 0U] = '\0'; /* Replaces the last space. */
    return text;
}
