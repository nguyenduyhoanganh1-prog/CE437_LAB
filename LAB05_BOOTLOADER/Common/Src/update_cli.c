/**
 * @file  update_cli.c
 * @brief Command line of the update protocol.
 */
#include "update_cli.h"

#include <stddef.h>
#include <string.h>

#include "app_error.h"
#include "board.h"
#include "diag_log.h"
#include "metadata.h"
#include "rtt_term.h"
#include "uart_port.h"
#include "update_manager.h"

#define MAX_WORDS  (5U)
#define HEX_BASE   (16U)
#define DEC_BASE   (10U)
#define NO_DIGIT   (0xFFU)
#define VERSION_MAJOR(v) ((unsigned long)((v) >> 8U))
#define VERSION_MINOR(v) ((unsigned long)((v) & 0xFFU))

static char s_line[UPDATE_CLI_LINE_SIZE];
static uint32_t s_length;
static bool s_too_long;
static update_cli_extra_t s_extra;

/* ---------- Parsing ---------- */

static uint8_t digit_value(char character)
{
    if ((character >= '0') && (character <= '9')) {
        return (uint8_t)(character - '0');
    }
    if ((character >= 'A') && (character <= 'F')) {
        return (uint8_t)((character - 'A') + 10);
    }
    if ((character >= 'a') && (character <= 'f')) {
        return (uint8_t)((character - 'a') + 10);
    }
    return NO_DIGIT;
}

/* Digits only, no sign, no blanks, no overflow. "0x" always means hexadecimal. */
static bool parse_number(const char *text, uint32_t base, uint32_t *value)
{
    uint32_t result = 0U;

    if (text == NULL) {
        return false;
    }
    if ((text[0] == '0') && ((text[1] == 'x') || (text[1] == 'X'))) {
        text = &text[2];
        base = HEX_BASE;
    }
    if (text[0] == '\0') {
        return false;
    }
    for (; *text != '\0'; text++) {
        const uint32_t digit = digit_value(*text);

        if ((digit >= base) || (result > ((UINT32_MAX - digit) / base))) {
            return false;
        }
        result = (result * base) + digit;
    }
    *value = result;
    return true;
}

/* All digits are checked before the bytes are used. */
static bool parse_hex_bytes(const char *text, uint8_t *bytes, uint32_t size, uint32_t *length)
{
    const size_t digits = (text == NULL) ? 0U : strlen(text);

    if ((digits == 0U) || ((digits % 2U) != 0U) || ((digits / 2U) > size)) {
        return false;
    }
    for (size_t i = 0U; i < digits; i += 2U) {
        const uint8_t high = digit_value(text[i]);
        const uint8_t low = digit_value(text[i + 1U]);

        if ((high == NO_DIGIT) || (low == NO_DIGIT)) {
            return false;
        }
        bytes[i / 2U] = (uint8_t)((high << 4U) | low);
    }
    *length = (uint32_t)(digits / 2U);
    return true;
}

/* Cut the line into words, in place. Missing words are NULL. */
static uint32_t split(char *line, char *words[MAX_WORDS])
{
    uint32_t count = 0U;

    while (*line != '\0') {
        while (*line == ' ') {
            *line = '\0';
            line++;
        }
        if (*line == '\0') {
            break;
        }
        if (count < MAX_WORDS) {
            words[count] = line;
        }
        count++;
        while ((*line != ' ') && (*line != '\0')) {
            line++;
        }
    }
    return count;
}

/* ---------- Commands ---------- */

static void syntax_error(const char *command)
{
    diag_log("UPD", "%s result=NACK reason=SYNTAX", command);
}

static void command_help(void)
{
    diag_log("HELP", "INFO | STATUS | SELFTEST (application) | RESET");
    diag_log("HELP", "BEGIN version size crc32 [FORCE] | size <= %lu, multiple of 4",
             (unsigned long)FLASH_MAP_SLOT_SIZE);
    diag_log("HELP", "DATA seq offset hex | <= %u bytes, multiple of 4", UPDATE_BLOCK_SIZE);
    diag_log("HELP", "END | ABORT | CONFIRM " UPDATE_CONFIRM_TOKEN " | FAULT META [ALL] (lab)");
}

static void command_info(void)
{
    const update_status_t *status = update_status();
    const metadata_t *metadata = &status->metadata;

    diag_log("INFO", "boot=v%lu.%lu running=%c active=%c target=%c verA=%lu verB=%lu state=%s "
             "slot_size=%lu block=%u",
             VERSION_MAJOR(metadata->boot_version), VERSION_MINOR(metadata->boot_version),
             flash_map_slot_name(status->running), flash_map_slot_name(metadata->active),
             flash_map_slot_name(status->target), (unsigned long)metadata->version[FW_SLOT_A],
             (unsigned long)metadata->version[FW_SLOT_B], fw_state_name(metadata->state),
             (unsigned long)FLASH_MAP_SLOT_SIZE, UPDATE_BLOCK_SIZE);
}

static void command_status(void)
{
    const update_status_t *status = update_status();
    const metadata_t *metadata = &status->metadata;

    diag_log("STATUS", "state=%s active=%c candidate=%c attempt=%lu reason=%s rx=%lu/%lu "
             "next=%lu record=%lu log_drop=%lu",
             fw_state_name(metadata->state), flash_map_slot_name(metadata->active),
             flash_map_slot_name(metadata->candidate), (unsigned long)metadata->attempt,
             fw_reason_name(metadata->reason), (unsigned long)status->received,
             (unsigned long)status->size, (unsigned long)status->next_sequence,
             (unsigned long)metadata->counter, (unsigned long)diag_log_dropped());
}

static void command_begin(char *const words[MAX_WORDS], uint32_t count, uint32_t now_ms)
{
    uint32_t version;
    uint32_t size;
    uint32_t crc;
    const bool force = (count == 5U) && (strcmp(words[4], "FORCE") == 0);
    fw_reason_t reason;

    if (((count != 4U) && !force) || !parse_number(words[1], DEC_BASE, &version) ||
        !parse_number(words[2], DEC_BASE, &size) || !parse_number(words[3], HEX_BASE, &crc)) {
        syntax_error("BEGIN");
        return;
    }
    reason = update_begin(version, size, crc, force, now_ms);
    diag_log("UPD", "BEGIN ver=%lu size=%lu crc=0x%08lX target=%c result=%s reason=%s",
             (unsigned long)version, (unsigned long)size, (unsigned long)crc,
             flash_map_slot_name(update_status()->target),
             (reason == FW_REASON_NONE) ? "ACCEPT" : "REJECT", fw_reason_name(reason));
}

static void command_data(char *const words[MAX_WORDS], uint32_t count, uint32_t now_ms)
{
    uint8_t bytes[UPDATE_BLOCK_SIZE];
    uint32_t sequence;
    uint32_t offset;
    uint32_t length;
    fw_reason_t reason;

    if ((count != 4U) || !parse_number(words[1], DEC_BASE, &sequence) ||
        !parse_number(words[2], DEC_BASE, &offset) ||
        !parse_hex_bytes(words[3], bytes, sizeof(bytes), &length)) {
        syntax_error("DATA");
        return;
    }
    reason = update_data(sequence, offset, bytes, length, now_ms);
    if (reason == FW_REASON_NONE) {
        diag_log("UPD", "DATA seq=%lu offset=%lu len=%lu result=ACK next=%lu",
                 (unsigned long)sequence, (unsigned long)offset, (unsigned long)length,
                 (unsigned long)update_status()->next_sequence);
    } else {
        diag_log("UPD", "DATA seq=%lu offset=%lu len=%lu result=NACK reason=%s expected_seq=%lu "
                 "expected_offset=%lu",
                 (unsigned long)sequence, (unsigned long)offset, (unsigned long)length,
                 fw_reason_name(reason), (unsigned long)update_status()->next_sequence,
                 (unsigned long)update_status()->received);
    }
}

static void command_end(void)
{
    const uint32_t received = update_status()->received; /* A failure clears them. */
    const uint32_t size = update_status()->size;
    fw_image_report_t report;
    const fw_reason_t reason = update_end(&report);

    if ((reason != FW_REASON_STATE) && (reason != FW_REASON_INCOMPLETE)) {
        diag_log("VERIFY", "header=%s size=%s crc=%s vector=%s signature=%s",
                 report.header_ok ? "OK" : "-", report.size_ok ? "OK" : "-",
                 report.crc_ok ? "OK" : "-", report.vector_ok ? "OK" : "-",
                 report.signature_ok ? "STUB_ACCEPT"
                                     : ((reason == FW_REASON_SIGNATURE) ? "STUB_REJECT" : "-"));
    }
    diag_log("UPD", "END rx=%lu/%lu result=%s reason=%s", (unsigned long)received,
             (unsigned long)size,
             (reason == FW_REASON_NONE) ? "ACCEPT" : "REJECT", fw_reason_name(reason));
}

static void command_result(const char *command, fw_reason_t reason)
{
    diag_log("UPD", "%s result=%s reason=%s", command,
             (reason == FW_REASON_NONE) ? "ACK" : "NACK", fw_reason_name(reason));
}

static void command_fault(char *const words[MAX_WORDS], uint32_t count)
{
    const bool all = (count == 3U) && (strcmp(words[2], "ALL") == 0);

    if ((count < 2U) || (strcmp(words[1], "META") != 0) || ((count > 2U) && !all)) {
        syntax_error("FAULT");
        return;
    }
    diag_log("FAULT", "metadata %s destroyed: %s, type RESET", all ? "journal" : "newest record",
             (metadata_damage(all) == APP_OK) ? "OK" : "ERROR");
}

static void execute(char *line, uint32_t now_ms)
{
    char *words[MAX_WORDS] = {NULL};
    const uint32_t count = split(line, words);

    if (count == 0U) {
        return;
    }
    if (strcmp(words[0], "DATA") == 0) {
        command_data(words, count, now_ms);
    } else if (strcmp(words[0], "BEGIN") == 0) {
        command_begin(words, count, now_ms);
    } else if (strcmp(words[0], "END") == 0) {
        command_end();
    } else if (strcmp(words[0], "ABORT") == 0) {
        command_result("ABORT", update_abort());
    } else if (strcmp(words[0], "CONFIRM") == 0) {
        command_result("CONFIRM", update_confirm(words[1]));
    } else if (strcmp(words[0], "INFO") == 0) {
        command_info();
    } else if (strcmp(words[0], "STATUS") == 0) {
        command_status();
    } else if (strcmp(words[0], "HELP") == 0) {
        command_help();
    } else if (strcmp(words[0], "FAULT") == 0) {
        command_fault(words, count);
    } else if (strcmp(words[0], "RESET") == 0) {
        diag_log("UPD", "RESET result=ACK state=%s", fw_state_name(update_status()->metadata.state));
        board_reset();
    } else if ((s_extra == NULL) || !s_extra(words[0])) {
        diag_log("UPD", "result=NACK reason=UNKNOWN_COMMAND, type HELP");
    }
}

/* ---------- Input ---------- */

void update_cli_init(update_cli_extra_t extra)
{
    s_length = 0U;
    s_too_long = false;
    s_extra = extra;
}

void update_cli_feed(char character, uint32_t now_ms)
{
    if ((character == '\r') || (character == '\n')) {
        if (s_too_long) {
            diag_log("UPD", "result=NACK reason=LINE_TOO_LONG max=%u",
                     (unsigned)(UPDATE_CLI_LINE_SIZE - 1U));
        } else if (s_length > 0U) {
            s_line[s_length] = '\0';
            execute(s_line, now_ms);
        }
        s_length = 0U;
        s_too_long = false;
        return;
    }
    if ((character < ' ') || (character > '~')) {
        character = '?'; /* Line noise must not hide in a command. */
    }
    if (s_length >= (UPDATE_CLI_LINE_SIZE - 1U)) {
        s_too_long = true;
        return;
    }
    s_line[s_length] = character;
    s_length++;
}

void update_cli_poll(uint32_t now_ms)
{
    uint8_t byte;

    while (uart_port_read(&byte) == APP_OK) {
        update_cli_feed((char)byte, now_ms);
    }
    while (rtt_term_read(&byte) == APP_OK) {
        update_cli_feed((char)byte, now_ms);
    }
}
