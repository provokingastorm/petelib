/**
 * @file check.h
 * @brief The CHECK macro shared by the test programs.
 */

#ifndef CHECK_H
#define CHECK_H

#include <stdio.h>

/**
 * @brief Test check helper.
 *
 * The caller supplies `checks_run` and `checks_failed` counters.
 * @param condition Expression that must be true for the check to pass.
 */
#define CHECK(condition)                                                           \
    do                                                                             \
    {                                                                              \
        checks_run += 1;                                                           \
        if (!(condition))                                                          \
        {                                                                          \
            checks_failed += 1;                                                    \
            printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);            \
        }                                                                          \
    } while (0)

#endif /* CHECK_H */
