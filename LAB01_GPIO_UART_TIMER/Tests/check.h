/**
 * @file  check.h
 * @brief Minimal assertion helper for the host tests. NOT part of the firmware.
 */
#ifndef CHECK_H
#define CHECK_H

#include <stdint.h>
#include <stdio.h>

static uint32_t s_checks;
static uint32_t s_failures;

#define CHECK(cond)                                                     \
    do {                                                                \
        s_checks++;                                                     \
        if (!(cond)) {                                                  \
            s_failures++;                                               \
            printf("  FAIL %s:%d  %s\n", __func__, __LINE__, #cond);    \
        }                                                               \
    } while (0)

static inline int check_report(void)
{
    printf("%lu checks, %lu failures\n", (unsigned long)s_checks, (unsigned long)s_failures);
    return (s_failures == 0U) ? 0 : 1;
}

#endif /* CHECK_H */
