/**
 * @file  test_cli.c
 * @brief Host tests for cli_parser. NOT part of the firmware build.
 *
 * Run with: sh Tests/run_tests.sh
 */
#include <string.h>

#include "check.h"
#include "cli_parser.h"

static cli_command_t parse(const char *text)
{
    cli_command_t command;

    memset(&command, 0xFF, sizeof(command));
    CHECK(cli_parse(text, &command) == APP_OK);
    return command;
}

static void test_simple_commands(void)
{
    static const struct {
        const char *text;
        cli_kind_t kind;
    } cases[] = {
        {"", CLI_EMPTY},             {"  \t ", CLI_EMPTY},        {"HELP", CLI_HELP},
        {" help ", CLI_HELP},        {"LOCK", CLI_LOCK},          {"Status", CLI_STATUS},
        {"RECOVER", CLI_RECOVER},    {"TEST SN", CLI_TEST_SN},    {"test drop", CLI_TEST_DROP},
        {"HELP ME", CLI_ERR_ARGS},   {"LOCK 1", CLI_ERR_ARGS},    {"TEST", CLI_ERR_ARGS},
        {"TEST X", CLI_ERR_ARGS},    {"TEST SN 1", CLI_ERR_ARGS}, {"HEL", CLI_ERR_UNKNOWN},
        {"HELPS", CLI_ERR_UNKNOWN},  {"22 F0 01", CLI_ERR_UNKNOWN},
        {"AUTO", CLI_ERR_ARGS},      {"AUTO MAYBE", CLI_ERR_ARGS},
        {"SECURE NOW", CLI_ERR_ARGS}, {"SECURE BAD 1", CLI_ERR_ARGS},
        {"NRC", CLI_ERR_ARGS},       {"NRC MAYBE", CLI_ERR_ARGS}, {"NRC ON 1", CLI_ERR_ARGS},
    };

    for (size_t i = 0U; i < (sizeof(cases) / sizeof(cases[0])); i++) {
        CHECK(parse(cases[i].text).kind == cases[i].kind);
    }
    CHECK((parse("AUTO ON").kind == CLI_AUTO) && parse("AUTO ON").enable);
    CHECK((parse("auto off").kind == CLI_AUTO) && !parse("auto off").enable);
    CHECK((parse("SECURE").kind == CLI_SECURE) && !parse("SECURE").enable);
    CHECK((parse("secure bad").kind == CLI_SECURE) && parse("secure bad").enable);
    CHECK((parse("NRC ON").kind == CLI_NRC) && parse("NRC ON").enable);
    CHECK((parse("nrc off").kind == CLI_NRC) && !parse("nrc off").enable);
}

static void test_read(void)
{
    CHECK((parse("READ F001").kind == CLI_READ) && (parse("READ F001").did == 0xF001U));
    CHECK((parse("read abcd ").kind == CLI_READ) && (parse("read abcd ").did == 0xABCDU));
    CHECK(parse("READ").kind == CLI_ERR_ARGS);
    CHECK(parse("READ F0 01").kind == CLI_ERR_ARGS);
    CHECK(parse("READ F00").kind == CLI_ERR_VALUE);
    CHECK(parse("READ F0").kind == CLI_ERR_VALUE);
    CHECK(parse("READ F0011").kind == CLI_ERR_VALUE);
    CHECK(parse("READ F001F0").kind == CLI_ERR_VALUE);
    CHECK(parse("READ 0xF1").kind == CLI_ERR_VALUE);
    CHECK(parse("READ GGGG").kind == CLI_ERR_VALUE);
}

static bool all_are(const cli_command_t *command, uint8_t value)
{
    for (uint32_t i = 0U; i < 6U; i++) {
        if (command->data[i] != value) {
            return false;
        }
    }
    return (command->kind == CLI_WRITE) && (command->length == 6U);
}

static void test_write(void)
{
    static const char *const bad_values[] = {
        "WRITE HEX 11223344556",   "WRITE HEX 1122334455",     "WRITE HEX 1122334455667",
        "WRITE HEX 11223344556677", "WRITE HEX 11223344556G", "WRITE HEX G12233445566",
    };
    const uint8_t expected[6] = {0x11, 0x22, 0x33, 0xAA, 0xBB, 0xFF};
    cli_command_t command = parse("WRITE MID");

    CHECK(all_are(&command, 0x00U));
    command = parse("write left");
    CHECK(all_are(&command, 0xAAU));
    command = parse("WRITE RIGHT");
    CHECK(all_are(&command, 0xFFU));
    command = parse("WRITE HEX 112233aAbBfF");
    CHECK((command.kind == CLI_WRITE) && (command.length == 6U));
    CHECK(memcmp(command.data, expected, 6U) == 0);

    for (size_t i = 0U; i < (sizeof(bad_values) / sizeof(bad_values[0])); i++) {
        CHECK(parse(bad_values[i]).kind == CLI_ERR_VALUE);
    }
    CHECK(parse("WRITE").kind == CLI_ERR_ARGS);
    CHECK(parse("WRITE UP").kind == CLI_ERR_ARGS);
    CHECK(parse("WRITE HEX").kind == CLI_ERR_ARGS);
    CHECK(parse("WRITE MID 1").kind == CLI_ERR_ARGS);
    CHECK(parse("WRITE HEX 11 22 33 44 55 66").kind == CLI_ERR_ARGS);
}

static void test_raw(void)
{
    const uint8_t expected[4] = {0x22, 0xF0, 0x01, 0xAB};
    char text[CLI_LINE_SIZE + 8U] = "RAW";
    cli_command_t command = parse("RAW 22 f001\tAB ");

    CHECK((command.kind == CLI_RAW) && (command.length == 4U));
    CHECK(memcmp(command.data, expected, 4U) == 0);
    CHECK(parse("RAW").kind == CLI_ERR_ARGS);
    CHECK(parse("RAW 2").kind == CLI_ERR_VALUE);
    CHECK(parse("RAW 2 2").kind == CLI_ERR_VALUE); /* Half bytes are not joined. */
    CHECK(parse("RAW 22 X").kind == CLI_ERR_VALUE);

    for (uint32_t i = 0U; i < CAN_TP_PDU_MAX; i++) {
        strcat(text, " 5A");
    }
    command = parse(text);
    CHECK((command.kind == CLI_RAW) && (command.length == CAN_TP_PDU_MAX));
    CHECK(strlen(text) < CLI_LINE_SIZE); /* The longest message can be typed. */
    strcat(text, "5A");
    CHECK(parse(text).kind == CLI_ERR_VALUE);
}

static cli_line_status_t feed(cli_line_t *line, const char *text)
{
    cli_line_status_t status = CLI_LINE_PENDING;

    while (*text != '\0') {
        status = cli_line_feed(line, (uint8_t)*text);
        text++;
    }
    return status;
}

static void test_line_assembly(void)
{
    cli_line_t line = {0};

    CHECK(feed(&line, "LOCK") == CLI_LINE_PENDING);
    CHECK(cli_line_feed(&line, '\r') == CLI_LINE_READY);
    CHECK(strcmp(line.text, "LOCK") == 0);
    CHECK(cli_line_feed(&line, '\n') == CLI_LINE_READY); /* CR LF: an empty line follows. */
    CHECK(strcmp(line.text, "") == 0);

    CHECK(feed(&line, "\b\bHELX\x7F\x01\x1B\xFFP\n") == CLI_LINE_READY);
    CHECK(strcmp(line.text, "HELP") == 0);

    for (uint32_t i = 0U; i < (CLI_LINE_SIZE - 1U); i++) {
        CHECK(cli_line_feed(&line, 'A') == CLI_LINE_PENDING);
    }
    CHECK(cli_line_feed(&line, '\r') == CLI_LINE_READY); /* Exactly full. */
    CHECK(strlen(line.text) == (CLI_LINE_SIZE - 1U));
    for (uint32_t i = 0U; i < 1000U; i++) {
        (void)cli_line_feed(&line, 'A');
    }
    CHECK(cli_line_feed(&line, '\r') == CLI_LINE_TOO_LONG);
    CHECK(feed(&line, "LOCK\r") == CLI_LINE_READY);
    CHECK(strcmp(line.text, "LOCK") == 0);
}

static void test_bad_arguments(void)
{
    cli_command_t command;

    CHECK(cli_parse(NULL, &command) == APP_ERR_PARAM);
    CHECK(cli_parse("HELP", NULL) == APP_ERR_PARAM);
    CHECK(cli_line_feed(NULL, 'A') == CLI_LINE_PENDING);
}

int main(void)
{
    test_simple_commands();
    test_read();
    test_write();
    test_raw();
    test_line_assembly();
    test_bad_arguments();
    return check_report();
}
