/**
 * @file test_math.c
 * @brief Checks for petelib's random helpers.
 *
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_test_math. Exits with 0
 * when every check passes.
 */

#include <stdio.h>

#include "check.h"
#include "petelib.h"

#define ROLL_COUNT 1000000

static int checks_run = 0;
static int checks_failed = 0;

/** @brief How many of ROLL_COUNT rolls succeed? */
static int count_successes(const float probability)
{
    int successes = 0;

    for (int roll = 0; roll < ROLL_COUNT; ++roll)
    {
        successes += plib_random_chance(probability) ? 1 : 0;
    }

    return successes;
}

static void test_random_chance(void)
{
    printf("random chance\n");
    SetRandomSeed(1u);

    CHECK(count_successes(1.0f) == ROLL_COUNT); /* certain means every time */
    CHECK(count_successes(0.0f) == 0);

    const int half = count_successes(0.5f);

    CHECK(half > ROLL_COUNT * 49 / 100 && half < ROLL_COUNT * 51 / 100);
}

int main(void)
{
    test_random_chance();

    printf("%d checks, %d failed\n", checks_run, checks_failed);
    return checks_failed == 0 ? 0 : 1;
}
