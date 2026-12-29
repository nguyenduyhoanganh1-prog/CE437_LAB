/**
 * @file  test_uds.c
 * @brief Host tests for uds, did_adc, sec_access, uds_server and uds_client.
 *
 * NOT part of the firmware build. Run with: sh Tests/run_tests.sh
 */
#include <string.h>

#include "check.h"
#include "did_adc.h"
#include "sec_access.h"
#include "uds_client.h"
#include "uds_server.h"

static uds_server_t server;
static uint16_t s_adc;
static app_error_t s_adc_result;
static const uint8_t s_start_config[6] = {1, 2, 3, 4, 5, 6};

static app_error_t fake_adc(uint16_t *raw)
{
    *raw = s_adc;
    return s_adc_result;
}

static void setup(void)
{
    s_adc = 2080U;
    s_adc_result = APP_OK;
    CHECK(uds_server_init(&server, fake_adc) == APP_OK);
}

static uds_server_response_t ask(const uint8_t *request, size_t length, uint32_t now)
{
    return uds_server_handle(&server, request, length, 0x1234U + now, now);
}

#define ASK(now, ...) \
    ask((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}), (now))

static bool is(const uds_server_response_t *r, const uint8_t *expected, size_t length)
{
    return (r->nrc == UDS_NRC_NONE) && (r->length == length) &&
           (memcmp(r->data, expected, length) == 0);
}

static void unlock(uint32_t now)
{
    uds_server_response_t seed = ASK(now, 0x27, 0x01);
    uint8_t key[6] = {0x27, 0x02};

    CHECK(seed.length == 6U);
    uds_key_from_seed(&seed.data[2], &key[2]);
    CHECK(ask(key, sizeof(key), now).nrc == UDS_NRC_NONE);
    CHECK(server.security.state == SEC_UNLOCKED);
}

/* ---------- Helpers ---------- */

static void test_lab_key_rule(void)
{
    const uint8_t seed[4] = {0x12, 0x34, 0x56, 0x78};
    const uint8_t lab_key[4] = {0x13, 0x35, 0x57, 0x79};
    const uint8_t carry[4] = {0xFF, 0x00, 0xFE, 0xFF};
    const uint8_t carry_key[4] = {0x00, 0x01, 0xFF, 0x00}; /* Each byte on its own. */
    uint8_t key[4];

    uds_key_from_seed(seed, key);
    CHECK(memcmp(key, lab_key, 4U) == 0);
    uds_key_from_seed(carry, key);
    CHECK(memcmp(key, carry_key, 4U) == 0);
}

static void test_nrc_texts(void)
{
    static const uint8_t codes[] = {0x00, 0x11, 0x12, 0x13, 0x22, 0x24, 0x31, 0x33, 0x35, 0x37};

    for (size_t i = 0U; i < sizeof(codes); i++) {
        CHECK(strcmp(uds_nrc_text((uds_nrc_t)codes[i]), "?") != 0);
    }
    CHECK(strcmp(uds_nrc_text((uds_nrc_t)0x78), "?") == 0);
}

static void test_adc_thresholds(void)
{
    static const struct {
        uint16_t raw, mv;
        did_adc_level_t level;
    } cases[] = {
        {0, 0, DID_ADC_LOW},         {620, 499, DID_ADC_LOW},    {621, 500, DID_ADC_OK},
        {2080, 1676, DID_ADC_OK},    {3475, 2800, DID_ADC_OK},   {3476, 2801, DID_ADC_HIGH},
        {4095, 3300, DID_ADC_HIGH},  {9999, 3300, DID_ADC_HIGH},
    };

    for (size_t i = 0U; i < (sizeof(cases) / sizeof(cases[0])); i++) {
        const did_adc_t v = did_adc_from_raw(cases[i].raw);

        CHECK(v.millivolts == cases[i].mv);
        CHECK(v.level == cases[i].level);
    }
    CHECK(strcmp(did_adc_level_text(DID_ADC_LOW), "LOW") == 0);
    CHECK(strcmp(did_adc_level_text(DID_ADC_OK), "OK") == 0);
    CHECK(strcmp(did_adc_level_text(DID_ADC_HIGH), "HIGH") == 0);
    CHECK(strcmp(did_adc_level_text((did_adc_level_t)7), "?") == 0);
}

static void test_adc_record_round_trip(void)
{
    uint8_t record[3];
    did_adc_t out;

    for (uint32_t raw = 0U; raw <= DID_ADC_RAW_MAX; raw++) {
        const did_adc_t in = did_adc_from_raw((uint16_t)raw);

        did_adc_encode(&in, record);
        CHECK((record[0] & 0xF0U) == 0U);
        CHECK(did_adc_decode(record, &out) == APP_OK);
        CHECK((out.raw == raw) && (out.level == in.level));
    }
    CHECK(did_adc_decode((const uint8_t[]){0x10, 0x00, 0x02}, &out) == APP_ERR_PARAM);
    CHECK(did_adc_decode((const uint8_t[]){0x08, 0x20, 0x02}, &out) == APP_ERR_PARAM);
}

/* ---------- 0x22 ---------- */

static void test_read_lab_example(void)
{
    const uint8_t expected[6] = {0x62, 0xF0, 0x01, 0x08, 0x20, 0x01};
    uds_server_response_t r;

    setup();
    r = ASK(0, 0x22, 0xF0, 0x01);
    CHECK(is(&r, expected, 6U));
}

static void test_read_refusals(void)
{
    setup();
    CHECK(ASK(0, 0x22).nrc == UDS_NRC_WRONG_LENGTH);
    CHECK(ASK(0, 0x22, 0xF0).nrc == UDS_NRC_WRONG_LENGTH);
    CHECK(ASK(0, 0x22, 0xF0, 0x01, 0x00).nrc == UDS_NRC_WRONG_LENGTH);
    CHECK(ASK(0, 0x22, 0xF0, 0x01, 0xF0, 0x02).nrc == UDS_NRC_WRONG_LENGTH); /* Two DIDs. */
    CHECK(ASK(0, 0x22, 0x12, 0x34).nrc == UDS_NRC_OUT_OF_RANGE);
    CHECK(ASK(0, 0x22, 0xF0, 0x02).nrc == UDS_NRC_OUT_OF_RANGE); /* F002 is write-only. */
    CHECK(ASK(0, 0x22, 0x12, 0x34).length == 0U);
    s_adc_result = APP_ERR_STATE;
    CHECK(ASK(0, 0x22, 0xF0, 0x01).nrc == UDS_NRC_CONDITIONS_NOT_CORRECT);
}

static void test_unknown_service_and_bad_arguments(void)
{
    const uint8_t request[1] = {0x3E};

    setup();
    CHECK(ASK(0, 0x10, 0x01).nrc == UDS_NRC_SERVICE_NOT_SUPPORTED);
    CHECK(ask(request, 0U, 0U).nrc == UDS_NRC_WRONG_LENGTH);
    CHECK(uds_server_handle(NULL, request, 1U, 0U, 0U).nrc == UDS_NRC_WRONG_LENGTH);
    CHECK(uds_server_handle(&server, NULL, 1U, 0U, 0U).nrc == UDS_NRC_WRONG_LENGTH);
    CHECK(uds_server_init(NULL, fake_adc) == APP_ERR_PARAM);
    CHECK(uds_server_init(&server, NULL) == APP_ERR_PARAM);
}

/* Extension: negative response 7F SID NRC, sent only when the NRC mode is on. */
static void test_negative_response_bytes(void)
{
    const uds_server_response_t response = uds_server_negative(0x22U, UDS_NRC_OUT_OF_RANGE);

    CHECK(response.nrc == UDS_NRC_OUT_OF_RANGE);
    CHECK(response.length == 3U);
    CHECK((response.data[0] == 0x7FU) && (response.data[1] == 0x22U) && (response.data[2] == 0x31U));
    CHECK(uds_server_negative(0x27U, UDS_NRC_DELAY_NOT_EXPIRED).data[2] == 0x37U);
}

/* ---------- 0x2E ---------- */

static void test_write_needs_unlock(void)
{
    const uint8_t expected[3] = {0x6E, 0xF0, 0x02};
    const uint8_t mid[6] = {0};
    uds_server_response_t r;

    setup();
    CHECK(ASK(0, 0x2E, 0xF0, 0x02, 0, 0, 0, 0, 0, 0).nrc == UDS_NRC_ACCESS_DENIED);
    CHECK(memcmp(server.config, s_start_config, 6U) == 0);
    (void)ASK(0, 0x27, 0x01); /* Waiting for a key is not unlocked either. */
    CHECK(ASK(0, 0x2E, 0xF0, 0x02, 0, 0, 0, 0, 0, 0).nrc == UDS_NRC_ACCESS_DENIED);
    CHECK(memcmp(server.config, s_start_config, 6U) == 0);
    unlock(0U);
    r = ASK(0, 0x2E, 0xF0, 0x02, 0, 0, 0, 0, 0, 0);
    CHECK(is(&r, expected, 3U));
    CHECK(memcmp(server.config, mid, 6U) == 0);
}

static void test_write_refusals_change_nothing(void)
{
    setup();
    unlock(0U);
    CHECK(ASK(0, 0x2E, 0xF0).nrc == UDS_NRC_WRONG_LENGTH);
    CHECK(ASK(0, 0x2E, 0xF0, 0x02, 1, 2, 3, 4, 5).nrc == UDS_NRC_WRONG_LENGTH);
    CHECK(ASK(0, 0x2E, 0xF0, 0x02, 9, 9, 9, 9, 9, 9, 9).nrc == UDS_NRC_WRONG_LENGTH);
    CHECK(ASK(0, 0x2E, 0xF0, 0x01, 9, 9, 9, 9, 9, 9).nrc == UDS_NRC_OUT_OF_RANGE);
    CHECK(memcmp(server.config, s_start_config, 6U) == 0);
}

/* ---------- 0x27 ---------- */

static void test_right_key_unlocks(void)
{
    const uint8_t expected[2] = {0x67, 0x02};
    uint8_t key[6] = {0x27, 0x02};
    uds_server_response_t r;

    setup();
    CHECK(server.security.state == SEC_LOCKED);
    r = ASK(0, 0x27, 0x01);
    CHECK((r.length == 6U) && (r.data[0] == 0x67U) && (r.data[1] == 0x01U));
    CHECK(server.security.state == SEC_WAIT_KEY);
    uds_key_from_seed(&r.data[2], &key[2]);
    r = ask(key, sizeof(key), 1U);
    CHECK(is(&r, expected, 2U));
    CHECK(server.security.state == SEC_UNLOCKED);
    CHECK(ask(key, sizeof(key), 2U).nrc == UDS_NRC_SEQUENCE_ERROR); /* Replay. */
    CHECK(server.security.state == SEC_UNLOCKED);
    CHECK(ASK(3, 0x27, 0x01).nrc == UDS_NRC_CONDITIONS_NOT_CORRECT);
    CHECK(server.security.state == SEC_UNLOCKED);
}

static void test_wrong_key_starts_a_lockout(void)
{
    uint8_t key[6] = {0x27, 0x02};
    uds_server_response_t seed;

    setup();
    seed = ASK(1000, 0x27, 0x01);
    uds_key_from_seed(&seed.data[2], &key[2]);
    key[5] ^= 0x01U;
    CHECK(ask(key, sizeof(key), 1000U).nrc == UDS_NRC_INVALID_KEY);
    CHECK(server.security.state == SEC_LOCKED);
    key[5] ^= 0x01U;
    CHECK(ask(key, sizeof(key), 1001U).nrc == UDS_NRC_SEQUENCE_ERROR); /* Seed is gone. */

    CHECK(ASK(1001, 0x27, 0x01).nrc == UDS_NRC_DELAY_NOT_EXPIRED);
    CHECK(sec_access_lockout_left(&server.security, 1001U) == 9999U);
    CHECK(ASK(10999, 0x27, 0x01).nrc == UDS_NRC_DELAY_NOT_EXPIRED);
    CHECK(ASK(11000, 0x27, 0x01).nrc == UDS_NRC_NONE);
    CHECK(sec_access_lockout_left(&server.security, 11000U) == 0U);
}

static void test_key_without_seed_is_harmless(void)
{
    setup();
    CHECK(ASK(0, 0x27, 0x02, 1, 2, 3, 4).nrc == UDS_NRC_SEQUENCE_ERROR);
    CHECK(sec_access_lockout_left(&server.security, 0U) == 0U);
    CHECK(ASK(0, 0x27, 0x01).nrc == UDS_NRC_NONE);
}

static void test_security_refusals(void)
{
    setup();
    CHECK(ASK(0, 0x27).nrc == UDS_NRC_WRONG_LENGTH);
    CHECK(ASK(0, 0x27, 0x01, 0x00).nrc == UDS_NRC_WRONG_LENGTH);
    CHECK(ASK(0, 0x27, 0x03).nrc == UDS_NRC_SUB_FUNCTION_NOT_SUPPORTED);
    (void)ASK(0, 0x27, 0x01);
    CHECK(ASK(0, 0x27, 0x02, 1, 2, 3).nrc == UDS_NRC_WRONG_LENGTH);
    CHECK(server.security.state == SEC_WAIT_KEY); /* A malformed try is not a wrong key. */
}

static void test_lock_does_not_end_a_lockout(void)
{
    setup();
    (void)ASK(0, 0x27, 0x01);
    (void)ASK(0, 0x27, 0x02, 0, 0, 0, 0);
    sec_access_lock(&server.security);
    CHECK(ASK(1, 0x27, 0x01).nrc == UDS_NRC_DELAY_NOT_EXPIRED);

    setup();
    unlock(0U);
    sec_access_lock(&server.security);
    CHECK(server.security.state == SEC_LOCKED);
    CHECK(ASK(1, 0x2E, 0xF0, 0x02, 0, 0, 0, 0, 0, 0).nrc == UDS_NRC_ACCESS_DENIED);
}

static void test_lockout_across_tick_wrap(void)
{
    const uint32_t start = UINT32_MAX - 100U;

    setup();
    (void)ASK(start, 0x27, 0x01);
    CHECK(ASK(start, 0x27, 0x02, 0, 0, 0, 0).nrc == UDS_NRC_INVALID_KEY);
    CHECK(ASK(start + 9999U, 0x27, 0x01).nrc == UDS_NRC_DELAY_NOT_EXPIRED);
    sec_access_process(&server.security, start + 10000U);
    CHECK(sec_access_lockout_left(&server.security, start + 1U) == 0U); /* Latched. */
    CHECK(ASK(start + 1U, 0x27, 0x01).nrc == UDS_NRC_NONE);
}

static void test_seeds_are_valid_and_differ(void)
{
    static const uint8_t zeros[4] = {0};
    static const uint8_t ones[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    sec_access_t sec;
    uint8_t seed[4];
    uint8_t previous[4] = {0};

    sec_access_init(&sec);
    for (uint32_t i = 0U; i < 5000U; i++) { /* entropy equal to the state gives x = 0. */
        const uint32_t entropy = ((i % 3U) == 0U) ? sec.generator : i;

        CHECK(sec_access_request_seed(&sec, entropy, 0U, seed) == UDS_NRC_NONE);
        CHECK(memcmp(seed, zeros, 4U) != 0);
        CHECK(memcmp(seed, ones, 4U) != 0);
        if ((i % 3U) != 0U) {
            CHECK(memcmp(seed, previous, 4U) != 0);
        }
        memcpy(previous, seed, 4U);
    }
    /* This input would give FFFFFFFF, so the generator has to take another step. */
    CHECK(sec_access_request_seed(&sec, sec.generator ^ 0x5E6CFCE7U, 0U, seed) == UDS_NRC_NONE);
    CHECK(memcmp(seed, ones, 4U) != 0);
    CHECK(strcmp(sec_access_state_text(SEC_LOCKED), "Locked") == 0);
    CHECK(strcmp(sec_access_state_text(SEC_WAIT_KEY), "WaitKey") == 0);
    CHECK(strcmp(sec_access_state_text(SEC_UNLOCKED), "Unlocked") == 0);
    CHECK(strcmp(sec_access_state_text((sec_state_t)9), "?") == 0);
}

/* ---------- Client ---------- */

static uds_client_t client;

static void open_request(const uint8_t *request, size_t length)
{
    client = (uds_client_t){0};
    CHECK(uds_client_start(&client, request, length, 100U) == APP_OK);
    uds_client_sent(&client, 100U);
}

static void test_client_matches_responses(void)
{
    const uint8_t read[3] = {0x22, 0xF0, 0x01};
    const uint8_t answer[6] = {0x62, 0xF0, 0x01, 0x08, 0x20, 0x01};
    const uint8_t other_did[6] = {0x62, 0xF0, 0x02, 0x08, 0x20, 0x01};
    const uint8_t negative[3] = {0x7F, 0x22, 0x31};
    const uint8_t other_negative[3] = {0x7F, 0x2E, 0x33};

    open_request(read, 3U);
    CHECK(uds_client_receive(&client, other_did, 6U) == UDS_CLIENT_FOREIGN);
    CHECK(uds_client_receive(&client, answer, 2U) == UDS_CLIENT_FOREIGN);
    CHECK(uds_client_receive(&client, other_negative, 3U) == UDS_CLIENT_FOREIGN);
    CHECK(uds_client_receive(&client, answer, 6U) == UDS_CLIENT_POSITIVE);
    CHECK(uds_client_receive(&client, answer, 6U) == UDS_CLIENT_UNEXPECTED);

    open_request(read, 3U);
    CHECK(uds_client_receive(&client, negative, 3U) == UDS_CLIENT_NEGATIVE);
    CHECK(client.state == UDS_CLIENT_IDLE);
}

static void test_client_tells_seed_from_key(void)
{
    const uint8_t seed_request[2] = {0x27, 0x01};
    const uint8_t key_answer[2] = {0x67, 0x02};
    const uint8_t seed_answer[6] = {0x67, 0x01, 1, 2, 3, 4};
    const uint8_t tester_present[2] = {0x3E, 0x00};
    const uint8_t present_answer[2] = {0x7E, 0x00};

    open_request(seed_request, 2U);
    CHECK(uds_client_receive(&client, key_answer, 2U) == UDS_CLIENT_FOREIGN);
    CHECK(uds_client_receive(&client, seed_answer, 6U) == UDS_CLIENT_POSITIVE);
    open_request(tester_present, 2U);
    CHECK(uds_client_receive(&client, present_answer, 2U) == UDS_CLIENT_POSITIVE);
    open_request(seed_request, 1U); /* Malformed on purpose: only the SID can match. */
    CHECK(uds_client_receive(&client, key_answer, 2U) == UDS_CLIENT_POSITIVE);
}

static void test_client_timeout(void)
{
    const uint8_t read[3] = {0x22, 0xF0, 0x01};

    client = (uds_client_t){0};
    CHECK(!uds_client_timed_out(&client, 5000U));
    CHECK(uds_client_start(&client, read, 3U, 0U) == APP_OK);
    CHECK(uds_client_start(&client, read, 3U, 0U) == APP_ERR_BUSY);
    CHECK(!uds_client_timed_out(&client, 5000U)); /* Still sending: CanTp watches that. */
    CHECK(uds_client_receive(&client, (const uint8_t[]){0x62, 0xF0, 0x01}, 3U) ==
          UDS_CLIENT_FOREIGN); /* Cannot be the answer to a request not yet sent. */
    uds_client_sent(&client, 5000U);
    uds_client_sent(&client, 5100U); /* Must not extend the timeout. */
    CHECK(!uds_client_timed_out(&client, 5149U));
    CHECK(uds_client_timed_out(&client, 5150U));
    CHECK(!uds_client_timed_out(&client, 5151U)); /* Reported once. */

    open_request(read, 3U);
    uds_client_cancel(&client);
    CHECK(!uds_client_timed_out(&client, 9999U));
    CHECK(uds_client_start(NULL, read, 3U, 0U) == APP_ERR_PARAM);
    CHECK(uds_client_start(&client, NULL, 3U, 0U) == APP_ERR_PARAM);
    CHECK(uds_client_start(&client, read, 0U, 0U) == APP_ERR_PARAM);
}

int main(void)
{
    test_lab_key_rule();
    test_nrc_texts();
    test_adc_thresholds();
    test_adc_record_round_trip();
    test_read_lab_example();
    test_read_refusals();
    test_unknown_service_and_bad_arguments();
    test_negative_response_bytes();
    test_write_needs_unlock();
    test_write_refusals_change_nothing();
    test_right_key_unlocks();
    test_wrong_key_starts_a_lockout();
    test_key_without_seed_is_harmless();
    test_security_refusals();
    test_lock_does_not_end_a_lockout();
    test_lockout_across_tick_wrap();
    test_seeds_are_valid_and_differ();
    test_client_matches_responses();
    test_client_tells_seed_from_key();
    test_client_timeout();
    return check_report();
}
