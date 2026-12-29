/**
 * @file  selftest.h
 * @brief Decides whether this image is fit to be confirmed.
 */
#ifndef SELFTEST_H
#define SELFTEST_H

#include <stdbool.h>

#include "flash_map.h"

typedef struct {
    bool image; /**< The whole image check again, on the running slot. */
    bool clock; /**< Core clock as designed. */
    bool ram;   /**< Pattern test of a small buffer. */
    bool demo;  /**< False if the image was built with the flag SELFTEST_FAIL. */
} selftest_result_t;

/** @brief Run all tests (a few ms). */
selftest_result_t selftest_run(fw_slot_t running);

/** @brief True if every single test passed. */
bool selftest_passed(selftest_result_t result);

#endif /* SELFTEST_H */
