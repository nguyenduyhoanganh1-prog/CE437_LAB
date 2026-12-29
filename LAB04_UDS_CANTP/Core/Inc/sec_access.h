/**
 * @file  sec_access.h
 * @brief SecurityAccess state machine of the ECU. Pure logic.
 *
 *   LOCKED --request seed--> WAIT_KEY --right key--> UNLOCKED
 *      ^                         |                      |
 *      +---- wrong key, 10 s ----+------ lock() --------+
 *
 * The seed comes from a simple generator and the key rule is trivial. This is
 * teaching material; never use it to protect a real ECU.
 */
#ifndef SEC_ACCESS_H
#define SEC_ACCESS_H

#include <stdbool.h>
#include <stdint.h>

#include "uds.h"

typedef enum { SEC_LOCKED = 0, SEC_WAIT_KEY, SEC_UNLOCKED } sec_state_t;

/** Do not access the fields directly. */
typedef struct {
    sec_state_t state;
    uint8_t seed[UDS_SEED_SIZE];
    uint32_t generator;
    bool lockout;
    uint32_t lockout_since_ms;
} sec_access_t;

/** @brief Power-on state: locked, no lockout. */
void sec_access_init(sec_access_t *sec);

/**
 * @brief Handle RequestSeed. A second request replaces the first seed.
 *
 * @param entropy Anything that changes, for example a cycle counter.
 * @return UDS_NRC_NONE and a seed, or the reason for refusing: lockout running,
 *         or already unlocked.
 */
uds_nrc_t sec_access_request_seed(sec_access_t *sec, uint32_t entropy, uint32_t now_ms,
                                  uint8_t seed[UDS_SEED_SIZE]);

/**
 * @brief Handle SendKey. Every seed is good for one try only.
 *
 * @return UDS_NRC_NONE (now unlocked), UDS_NRC_INVALID_KEY (lockout starts) or
 *         UDS_NRC_SEQUENCE_ERROR (no seed is waiting; nothing changes).
 */
uds_nrc_t sec_access_send_key(sec_access_t *sec, const uint8_t key[UDS_SEED_SIZE],
                              uint32_t now_ms);

/** @brief Back to locked. A running lockout goes on, or it could be bypassed. */
void sec_access_lock(sec_access_t *sec);

/** @brief End the lockout in time. Call from the main loop. */
void sec_access_process(sec_access_t *sec, uint32_t now_ms);

/** @brief Remaining lockout in ms, 0 if none is running. */
uint32_t sec_access_lockout_left(const sec_access_t *sec, uint32_t now_ms);

/** @brief "Locked", "WaitKey" or "Unlocked". */
const char *sec_access_state_text(sec_state_t state);

#endif /* SEC_ACCESS_H */
