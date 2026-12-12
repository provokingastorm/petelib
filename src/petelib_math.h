/*
 * petelib_math.h
 * ----------------------------------------------------------------------------
 * Small Vector2 helpers and random helpers built on raylib's RNG.
 * ----------------------------------------------------------------------------
 */

#ifndef PETELIB_MATH_H
#define PETELIB_MATH_H

#include <stdbool.h>

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /* Unit vector pointing in the direction of an angle in radians. */
    Vector2 plib_vector2_from_angle(float angle_radians);

    /* Unit vector rotated 90 degrees clockwise (screen space) from the input. */
    Vector2 plib_vector2_perpendicular(Vector2 direction);

    /* Returns the normalized vector, or a zero vector when the input is ~zero. */
    Vector2 plib_vector2_safe_normalize(Vector2 vector);

    /* Reduces a velocity towards zero using a simple linear decay. */
    Vector2 plib_decay_velocity(Vector2 velocity, float decay_per_second, float delta_seconds);

    /* Returns a random float in [min_value, max_value] using raylib's RNG. */
    float plib_random_float_range(float min_value, float max_value);

    /* Returns true with the given probability (0.0 .. 1.0). */
    bool plib_random_chance(float probability);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_MATH_H */
