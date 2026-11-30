/**
 * @file  cli_parser.c
 * @brief Line assembly and command parsing.
 */
#include "cli_parser.h"

#include <stddef.h>

#define CHAR_BACKSPACE (0x08U)
#define CHAR_DELETE    (0x7FU)
#define CHAR_FIRST     (0x20U) /* Printable ASCII range. */
#define CHAR_LAST      (0x7EU)
#define MAX_TOKENS     (5U) /* One more than any command needs, to detect extras. */
#define VALUE_MAX      (255U)
#define BASE_DEC       (10U)
#define BASE_HEX       (16U)
#define HEX_PREFIX_LEN (2U)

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

/* Value of one digit, or the base itself when the character is not a digit. */
static uint32_t digit_value(char c, uint32_t base)
{
    const char upper = to_upper(c);
    uint32_t value = base;

    if ((upper >= '0') && (upper <= '9')) {
        value = (uint32_t)(upper - '0');
    } else if ((upper >= 'A') && (upper <= 'F')) {
        value = (uint32_t)(upper - 'A') + BASE_DEC;
    } else {
        /* Not a digit. */
    }
    return (value < base) ? value : base;
}

static bool parse_byte(const token_t *token, uint8_t *out)
{
    uint32_t base = BASE_DEC;
    uint32_t value = 0U;
    size_t i = 0U;

    if ((token->length > HEX_PREFIX_LEN) && (token->text[0] == '0') &&
        (to_upper(token->text[1]) == 'X')) {
        base = BASE_HEX;
        i = HEX_PREFIX_LEN;
    }

    for (; i < token->length; i++) {
        const uint32_t digit = digit_value(token->text[i], base);

        if (digit >= base) {
            return false;
        }
        value = (value * base) + digit;
        if (value > VALUE_MAX) {
            return false; /* Checked per digit, so value can never overflow. */
        }
    }

    *out = (uint8_t)value;
    return true;
}

static cli_kind_t parse_set(const token_t *tokens, size_t count, cli_command_t *command)
{
    if (count != 3U) {
        return CLI_ERR_ARGS;
    }
    if (!parse_byte(&tokens[1], &command->value0) || !parse_byte(&tokens[2], &command->value1)) {
        return CLI_ERR_VALUE;
    }
    return CLI_SET;
}

static bool parse_on_off(const token_t *token, bool *enable)
{
    *enable = token_is(token, "ON");
    return *enable || token_is(token, "OFF");
}

static cli_kind_t parse_counter_test(const token_t *tokens, size_t count, cli_command_t *command)
{
    cli_kind_t kind = CLI_ERR_ARGS;

    if ((count == 3U) && token_is(&tokens[2], "REPEAT")) {
        kind = CLI_TEST_CTR_REPEAT;
    } else if ((count == 4U) && token_is(&tokens[2], "SKIP")) {
        kind = CLI_TEST_CTR_SKIP;
    } else if ((count == 4U) && token_is(&tokens[2], "LOSE")) {
        kind = CLI_TEST_CTR_LOSE;
    } else {
        /* Keep CLI_ERR_ARGS. */
    }

    if ((count == 4U) && (kind != CLI_ERR_ARGS) && !parse_byte(&tokens[3], &command->value0)) {
        kind = CLI_ERR_VALUE;
    }
    return kind;
}

static cli_kind_t parse_test(const token_t *tokens, size_t count, cli_command_t *command)
{
    cli_kind_t kind = CLI_ERR_ARGS;

    if ((count == 3U) && token_is(&tokens[1], "CRC")) {
        kind = parse_on_off(&tokens[2], &command->enable) ? CLI_TEST_CRC : CLI_ERR_ARGS;
    } else if ((count >= 3U) && token_is(&tokens[1], "CTR")) {
        kind = parse_counter_test(tokens, count, command);
    } else if ((count == 2U) && token_is(&tokens[1], "ARB")) {
        kind = CLI_TEST_ARB;
    } else if ((count == 2U) && token_is(&tokens[1], "HOLD")) {
        kind = CLI_TEST_HOLD;
    } else {
        /* Keep CLI_ERR_ARGS. */
    }
    return kind;
}

static cli_kind_t parse_trace(const token_t *tokens, size_t count, cli_command_t *command)
{
    return ((count == 2U) && parse_on_off(&tokens[1], &command->enable)) ? CLI_TRACE
                                                                         : CLI_ERR_ARGS;
}

app_error_t cli_parse(const char *text, cli_command_t *command)
{
    token_t tokens[MAX_TOKENS];
    size_t count;

    if ((text == NULL) || (command == NULL)) {
        return APP_ERR_PARAM;
    }

    *command = (cli_command_t){.kind = CLI_ERR_UNKNOWN};
    count = split(text, tokens);

    if (count == 0U) {
        command->kind = CLI_EMPTY;
    } else if (token_is(&tokens[0], "SET")) {
        command->kind = parse_set(tokens, count, command);
    } else if (token_is(&tokens[0], "TEST")) {
        command->kind = parse_test(tokens, count, command);
    } else if (token_is(&tokens[0], "TRACE")) {
        command->kind = parse_trace(tokens, count, command);
    } else if (token_is(&tokens[0], "RECOVER")) {
        command->kind = (count == 1U) ? CLI_RECOVER : CLI_ERR_ARGS;
    } else if (token_is(&tokens[0], "STATUS")) {
        command->kind = (count == 1U) ? CLI_STATUS : CLI_ERR_ARGS;
    } else if (token_is(&tokens[0], "HELP")) {
        command->kind = (count == 1U) ? CLI_HELP : CLI_ERR_ARGS;
    } else {
        /* Keep CLI_ERR_UNKNOWN. */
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
