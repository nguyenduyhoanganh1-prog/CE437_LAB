/**
 * @file  sec_access.c
 * @brief SecurityAccess state machine of the ECU.
 */
#include "sec_access.h"

#include <string.h>

#include "diag_config.h"

#define GENERATOR_START (0x2F6E2B1U) /* Any value except 0, where xorshift gets stuck. */
#define SEED_FORBIDDEN_LOW  (0x00000000U)
#define SEED_FORBIDDEN_HIGH (0xFFFFFFFFU)
#define BITS_PER_BYTE (8U)

/* One step of the well-known 32-bit xorshift generator. */
static uint32_t next_random(uint32_t value)
{
    value ^= value << 13U;
    value ^= value >> 17U;
    value ^= value << 5U;
    return value;
}

static uint32_t make_seed(sec_access_t *sec, uint32_t entropy)
{
    uint32_t value = sec->generator ^ entropy;

    if (value == 0U) {
        value = GENERATOR_START;
    }
    do {
        value = next_random(value); /* Never becomes 0; ends after two steps at most. */
    } while ((value == SEED_FORBIDDEN_LOW) || (value == SEED_FORBIDDEN_HIGH));

    sec->generator = value;
    return value;
}

static bool lockout_is_over(const sec_access_t *sec, uint32_t now_ms)
{
    return (uint32_t)(now_ms - sec->lockout_since_ms) >= DIAG_LOCKOUT_MS;
}

/* A seed is never accepted twice. */
static void forget_seed(sec_access_t *sec)
{
    (void)memset(sec->seed, 0, sizeof(sec->seed));
}

void sec_access_init(sec_access_t *sec)
{
    *sec = (sec_access_t){.state = SEC_LOCKED, .generator = GENERATOR_START};
}

uds_nrc_t sec_access_request_seed(sec_access_t *sec, uint32_t entropy, uint32_t now_ms,
                                  uint8_t seed[UDS_SEED_SIZE])
{
    uint32_t value;

    sec_access_process(sec, now_ms);
    if (sec->lockout) {
        return UDS_NRC_DELAY_NOT_EXPIRED;
    }
    if (sec->state == SEC_UNLOCKED) {
        return UDS_NRC_CONDITIONS_NOT_CORRECT;
    }

    value = make_seed(sec, entropy);
    for (uint32_t i = 0U; i < UDS_SEED_SIZE; i++) {
        sec->seed[i] = (uint8_t)(value >> (BITS_PER_BYTE * (UDS_SEED_SIZE - 1U - i)));
    }
    (void)memcpy(seed, sec->seed, UDS_SEED_SIZE);
    sec->state = SEC_WAIT_KEY;
    return UDS_NRC_NONE;
}

uds_nrc_t sec_access_send_key(sec_access_t *sec, const uint8_t key[UDS_SEED_SIZE],
                              uint32_t now_ms)
{
    uint8_t expected[UDS_SEED_SIZE];

    if (sec->state != SEC_WAIT_KEY) {
        return UDS_NRC_SEQUENCE_ERROR;
    }

    uds_key_from_seed(sec->seed, expected);
    forget_seed(sec);
    if (memcmp(key, expected, sizeof(expected)) != 0) {
        sec->state = SEC_LOCKED;
        sec->lockout = true;
        sec->lockout_since_ms = now_ms;
        return UDS_NRC_INVALID_KEY;
    }
    sec->state = SEC_UNLOCKED;
    return UDS_NRC_NONE;
}

void sec_access_lock(sec_access_t *sec)
{
    sec->state = SEC_LOCKED;
    forget_seed(sec);
}

void sec_access_process(sec_access_t *sec, uint32_t now_ms)
{
    /* Latched, so an old lockout cannot come back when the tick wraps around. */
    if (sec->lockout && lockout_is_over(sec, now_ms)) {
        sec->lockout = false;
    }
}

uint32_t sec_access_lockout_left(const sec_access_t *sec, uint32_t now_ms)
{
    if (!sec->lockout || lockout_is_over(sec, now_ms)) {
        return 0U;
    }
    return DIAG_LOCKOUT_MS - (uint32_t)(now_ms - sec->lockout_since_ms);
}

const char *sec_access_state_text(sec_state_t state)
{
    switch (state) {
    case SEC_LOCKED:
        return "Locked";
    case SEC_WAIT_KEY:
        return "WaitKey";
    case SEC_UNLOCKED:
        return "Unlocked";
    default:
        return "?";
    }
}
