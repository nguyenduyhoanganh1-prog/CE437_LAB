/* Decides whether this image is fit to be confirmed. */
#ifndef SELFTEST_H
#define SELFTEST_H

#include <stdbool.h>

#include "flash_map.h"

typedef struct {
    bool image;
    bool clock;
    bool ram;
    bool demo;
} selftest_result_t;

/* Run all tests (a few ms). */
selftest_result_t selftest_run(fw_slot_t running);

/* True if every single test passed. */
bool selftest_passed(selftest_result_t result);

#endif /* SELFTEST_H */
