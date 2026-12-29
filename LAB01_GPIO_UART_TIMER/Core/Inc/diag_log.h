/* UART log lines with a millisecond time stamp: "    1234 [TAG] text".
 *
 * Never blocks: a line that does not fit in the UART buffer is dropped and
 * counted. Main loop only, never call it from an interrupt. */
#ifndef DIAG_LOG_H
#define DIAG_LOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DIAG_LOG_HEX_SIZE(bytes) ((bytes) * 3U) /* "AA BB" and the final NUL. */

#if defined(__GNUC__)
#define DIAG_LOG_PRINTF __attribute__((format(printf, 2, 3)))
#else
#define DIAG_LOG_PRINTF
#endif

/* Time used for the next lines. Call at the start of every loop. */
void diag_log_set_time(uint32_t now_ms);

/* Switch the detail lines on or off; off keeps the 1 s read short. */
void diag_log_set_detail(bool on);

/* Write one line; the line end is added. */
void diag_log(const char *tag, const char *format, ...) DIAG_LOG_PRINTF;

/* Like diag_log(), but only while detail is on. */
void diag_log_detail(const char *tag, const char *format, ...) DIAG_LOG_PRINTF;

/* Lines lost because the UART buffer was full. */
uint32_t diag_log_dropped(void);

/* Format bytes as "AA BB CC". Bytes that do not fit are left out. */
const char *diag_log_hex(char *text, size_t size, const uint8_t *bytes, size_t length);

#endif /* DIAG_LOG_H */
