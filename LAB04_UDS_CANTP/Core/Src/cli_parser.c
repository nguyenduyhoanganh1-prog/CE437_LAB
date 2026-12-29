/**
 * @file  cli_parser.c
 * @brief Line assembly and command parsing.
 */
#include "cli_parser.h"

#include <stddef.h>
#include <string.h>

#define CHAR_BACKSPACE (0x08U)
#define CHAR_DELETE    (0x7FU)
#define CHAR_FIRST     (0x20U) /* Printable ASCII range. */
#define CHAR_LAST      (0x7EU)
#define MAX_TOKENS     (4U) /* One more than any command needs, to detect extras. */
#define HEX_BASE          (16U)
#define HEX_LETTER_OFFSET (10U)
#define BITS_PER_BYTE     (8U)
#define DID_SIZE          (2U)

/* Patterns of the lab sheet for WRITE. */
#define PATTERN_MID   (0x00U)
#define PATTERN_LEFT  (0xAAU)
#define PATTERN_RIGHT (0xFFU)

typedef struct {
    const char *text;
    size_t length;
} token_t;

static char to_upper(char c)
{
    return ((c >= 'a') && (c <= 'z')) ? (char)(c - 'a' + 'A') : c;
}

static bool is_space(char c)
{
    return (c == ' ') || (c == '\t');
}

static bool token_is(const token_t *token, const char *word)
{
    size_t i = 0U;

    while ((i < token->length) && (word[i] != '\0') && (to_upper(token->text[i]) == word[i])) {
        i++;
    }
    return (i == token->length) && (word[i] == '\0');
}

/* Split into at most MAX_TOKENS words; more words also give MAX_TOKENS. */
static size_t split(const char *text, token_t tokens[MAX_TOKENS])
{
    size_t count = 0U;
    const char *p = text;

    while (count < MAX_TOKENS) {
        while (is_space(*p)) {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        tokens[count].text = p;
        while ((*p != '\0') && !is_space(*p)) {
            p++;
        }
        tokens[count].length = (size_t)(p - tokens[count].text);
        count++;
    }
    return count;
}

/* Value of one hex digit, or HEX_BASE when the character is not one. */
static uint32_t hex_value(char c)
{
    const char upper = to_upper(c);
    uint32_t value = HEX_BASE;

    if ((upper >= '0') && (upper <= '9')) {
        value = (uint32_t)(upper - '0');
    } else if ((upper >= 'A') && (upper <= 'F')) {
        value = (uint32_t)(upper - 'A') + HEX_LETTER_OFFSET;
    } else {
        /* Not a digit. */
    }
    return value;
}

/* Read pairs of hex digits up to the end of the text; blanks between pairs are
 * fine. False on any other character, half a byte, no byte or too many. */
static bool parse_hex(const char *text, uint8_t *bytes, size_t max, uint8_t *length)
{
    size_t count = 0U;
    const char *p = text;

    for (;;) {
        while (is_space(*p)) {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        const uint32_t high = hex_value(p[0]);
        const uint32_t low = (high < HEX_BASE) ? hex_value(p[1]) : HEX_BASE;

        if ((low >= HEX_BASE) || (count >= max)) {
            return false;
        }
        bytes[count] = (uint8_t)((high * HEX_BASE) + low);
        count++;
        p = &p[2];
    }
    *length = (uint8_t)count;
    return count > 0U;
}

static bool parse_on_off(const token_t *token, bool *enable)
{
    *enable = token_is(token, "ON");
    return *enable || token_is(token, "OFF");
}

static cli_kind_t parse_read(const token_t *tokens, size_t count, cli_command_t *command)
{
    uint8_t bytes[DID_SIZE];
    uint8_t length = 0U;

    if (count != 2U) {
        return CLI_ERR_ARGS;
    }
    if (!parse_hex(tokens[1].text, bytes, sizeof(bytes), &length) || (length != DID_SIZE)) {
        return CLI_ERR_VALUE;
    }
    command->did = (uint16_t)(((uint16_t)bytes[0] << BITS_PER_BYTE) | bytes[1]);
    return CLI_READ;
}

static cli_kind_t parse_write(const token_t *tokens, size_t count, cli_command_t *command)
{
    uint8_t pattern;

    if ((count == 3U) && token_is(&tokens[1], "HEX")) {
        /* One word of exactly 12 digits, so a missing digit cannot go unnoticed. */
        return ((tokens[2].length == (2U * DIAG_DID_CONFIG_SIZE)) &&
                parse_hex(tokens[2].text, command->data, DIAG_DID_CONFIG_SIZE, &command->length))
                   ? CLI_WRITE
                   : CLI_ERR_VALUE;
    }
    if (count != 2U) {
        return CLI_ERR_ARGS;
    }

    if (token_is(&tokens[1], "MID")) {
        pattern = PATTERN_MID;
    } else if (token_is(&tokens[1], "LEFT")) {
        pattern = PATTERN_LEFT;
    } else if (token_is(&tokens[1], "RIGHT")) {
        pattern = PATTERN_RIGHT;
    } else {
        return CLI_ERR_ARGS;
    }
    (void)memset(command->data, pattern, DIAG_DID_CONFIG_SIZE);
    command->length = DIAG_DID_CONFIG_SIZE;
    return CLI_WRITE;
}

static cli_kind_t parse_secure(const token_t *tokens, size_t count, cli_command_t *command)
{
    command->enable = (count == 2U) && token_is(&tokens[1], "BAD");
    return ((count == 1U) || command->enable) ? CLI_SECURE : CLI_ERR_ARGS;
}

static cli_kind_t parse_raw(const token_t *tokens, size_t count, cli_command_t *command)
{
    if (count < 2U) {
        return CLI_ERR_ARGS;
    }
    return parse_hex(tokens[1].text, command->data, sizeof(command->data), &command->length)
               ? CLI_RAW
               : CLI_ERR_VALUE;
}

static cli_kind_t parse_auto(const token_t *tokens, size_t count, cli_command_t *command)
{
    return ((count == 2U) && parse_on_off(&tokens[1], &command->enable)) ? CLI_AUTO : CLI_ERR_ARGS;
}

static cli_kind_t parse_nrc(const token_t *tokens, size_t count, cli_command_t *command)
{
    return ((count == 2U) && parse_on_off(&tokens[1], &command->enable)) ? CLI_NRC : CLI_ERR_ARGS;
}

static cli_kind_t parse_test(const token_t *tokens, size_t count, cli_command_t *command)
{
    cli_kind_t kind = CLI_ERR_ARGS;

    (void)command;
    if ((count == 2U) && token_is(&tokens[1], "SN")) {
        kind = CLI_TEST_SN;
    } else if ((count == 2U) && token_is(&tokens[1], "DROP")) {
        kind = CLI_TEST_DROP;
    } else {
        /* Keep CLI_ERR_ARGS. */
    }
    return kind;
}

app_error_t cli_parse(const char *text, cli_command_t *command)
{
    static const struct {
        const char *word;
        cli_kind_t kind; /* Result of a command without arguments. */
        cli_kind_t (*parse)(const token_t *tokens, size_t count, cli_command_t *command);
    } commands[] = {
        {"HELP", CLI_HELP, NULL},       {"READ", CLI_READ, parse_read},
        {"WRITE", CLI_WRITE, parse_write}, {"SECURE", CLI_SECURE, parse_secure},
        {"LOCK", CLI_LOCK, NULL},       {"STATUS", CLI_STATUS, NULL},
        {"AUTO", CLI_AUTO, parse_auto}, {"RAW", CLI_RAW, parse_raw},
        {"TEST", CLI_TEST_SN, parse_test}, {"RECOVER", CLI_RECOVER, NULL},
        {"NRC", CLI_NRC, parse_nrc},
    };
    token_t tokens[MAX_TOKENS];
    size_t count;

    if ((text == NULL) || (command == NULL)) {
        return APP_ERR_PARAM;
    }

    *command = (cli_command_t){.kind = CLI_ERR_UNKNOWN};
    count = split(text, tokens);
    if (count == 0U) {
        command->kind = CLI_EMPTY;
        return APP_OK;
    }

    for (size_t i = 0U; i < (sizeof(commands) / sizeof(commands[0])); i++) {
        if (token_is(&tokens[0], commands[i].word)) {
            if (commands[i].parse != NULL) {
                command->kind = commands[i].parse(tokens, count, command);
            } else {
                command->kind = (count == 1U) ? commands[i].kind : CLI_ERR_ARGS;
            }
            break;
        }
    }
    return APP_OK;
}

static cli_line_status_t finish_line(cli_line_t *line)
{
    const bool overflow = line->overflow;

    line->text[line->length] = '\0';
    line->length = 0U;
    line->overflow = false;
    return overflow ? CLI_LINE_TOO_LONG : CLI_LINE_READY;
}

cli_line_status_t cli_line_feed(cli_line_t *line, uint8_t byte)
{
    if (line == NULL) {
        return CLI_LINE_PENDING;
    }
    if ((byte == (uint8_t)'\r') || (byte == (uint8_t)'\n')) {
        return finish_line(line);
    }

    if ((byte == CHAR_BACKSPACE) || (byte == CHAR_DELETE)) {
        if (line->length > 0U) {
            line->length--;
        }
    } else if ((byte < CHAR_FIRST) && (byte != (uint8_t)'\t')) {
        /* Ignore control characters. */
    } else if (byte > CHAR_LAST) {
        /* Ignore anything outside ASCII. */
    } else if (line->length < (CLI_LINE_SIZE - 1U)) {
        line->text[line->length] = (char)byte;
        line->length++;
    } else {
        line->overflow = true;
    }
    return CLI_LINE_PENDING;
}
