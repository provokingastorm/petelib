/*
 * petelib_random.h
 * ----------------------------------------------------------------------------
 * Random number helpers built on raylib's RNG (GetRandomValue), so seeding
 * with SetRandomSeed affects them too.
 * ----------------------------------------------------------------------------
 */

#ifndef PETELIB_RANDOM_H
#define PETELIB_RANDOM_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /* Returns a random float in [min_value, max_value] using raylib's RNG. */
    float pl_random_float_range(float min_value, float max_value);

    /* Returns true with the given probability (0.0 .. 1.0). */
    bool pl_random_chance(float probability);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_RANDOM_H */
