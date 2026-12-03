/*
 * petelib_random.c - random number helpers built on raylib's RNG.
 */

#include "petelib_random.h"
#include "raylib.h"

#define PL_RANDOM_RESOLUTION 10000

float pl_random_float_range(const float min_value, const float max_value)
{
    const float fraction =
        (float)GetRandomValue(0, PL_RANDOM_RESOLUTION) / (float)PL_RANDOM_RESOLUTION;
    return min_value + fraction * (max_value - min_value);
}

bool pl_random_chance(const float probability)
{
    return pl_random_float_range(0.0f, 1.0f) < probability;
}
