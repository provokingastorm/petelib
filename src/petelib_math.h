/**
 * @file petelib_math.h
 * @brief Small Vector2 helpers and random helpers built on raylib's RNG.
 */

#ifndef PETELIB_MATH_H
#define PETELIB_MATH_H

#include <stdbool.h>
#include <stdint.h>

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * @brief Unit vector pointing in the direction of an angle.
     * @param angle_radians Angle in radians.
     * @return The unit vector.
     */
    Vector2 plib_vector2_from_angle(float angle_radians);

    /**
     * @brief Unit vector rotated 90 degrees clockwise (screen space) from the input.
     * @param direction Vector to rotate.
     * @return The rotated vector.
     */
    Vector2 plib_vector2_perpendicular(Vector2 direction);

    /**
     * @brief Normalizes a vector without dividing by zero.
     * @param vector Vector to normalize.
     * @return The normalized vector, or a zero vector when the input is ~zero.
     */
    Vector2 plib_vector2_safe_normalize(Vector2 vector);

    /**
     * @brief Reduces a velocity towards zero using a simple linear decay.
     * @param velocity Current velocity.
     * @param decay_per_second Decay rate per second.
     * @param delta_seconds Time step in seconds.
     * @return The reduced velocity.
     */
    Vector2 plib_decay_velocity(Vector2 velocity, float decay_per_second, float delta_seconds);

    /**
     * @brief Random float in [min_value, max_value] using raylib's RNG.
     * @param min_value Lower bound.
     * @param max_value Upper bound.
     * @return The random value.
     */
    float plib_random_float_range(float min_value, float max_value);

    /**
     * @brief Rolls a chance.
     * @param probability Probability of success (0.0 .. 1.0).
     * @return true with the given probability: never at 0, always at 1.
     */
    bool plib_random_chance(float probability);

    /**
     * @brief plib_random_float_range from a stream of the caller's own.
     *
     * The other two functions share raylib's generator.  With a stream, the numbers depend on
     * nothing else, so a replay or another computer gets the same ones.
     * @param[in,out] stream The stream's state.  Start it with any seed.
     * @param min_value Lower bound.
     * @param max_value Upper bound.
     * @return The random value.
     */
    float plib_random_float_range_from(uint64_t *stream, float min_value, float max_value);

    /**
     * @brief plib_random_chance from a stream of the caller's own.
     * @param[in,out] stream The stream's state.
     * @param probability Probability of success (0.0 .. 1.0).
     * @return true with the given probability: never at 0, always at 1.
     */
    bool plib_random_chance_from(uint64_t *stream, float probability);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_MATH_H */
