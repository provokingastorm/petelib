/**
 * @file petelib_math.c
 * @brief Vector and random helpers on top of raylib.
 */

#include <math.h>

#include "petelib_core.h"
#include "petelib_math.h"
#include "raymath.h"

#define PLIB_SMALL_LENGTH_EPSILON 0.0001f
#define PLIB_RANDOM_RESOLUTION 10000

Vector2 plib_vector2_from_angle(const float angle_radians)
{
    return (Vector2){ cosf(angle_radians), sinf(angle_radians) };
}

Vector2 plib_vector2_perpendicular(const Vector2 direction)
{
    return (Vector2){ -direction.y, direction.x };
}

Vector2 plib_vector2_safe_normalize(const Vector2 vector)
{
    const float length = Vector2Length(vector);

    if (length < PLIB_SMALL_LENGTH_EPSILON)
    {
        return (Vector2){ 0.0f, 0.0f };
    }

    return Vector2Scale(vector, 1.0f / length);
}

Vector2 plib_decay_velocity(const Vector2 velocity, const float decay_per_second,
                          const float delta_seconds)
{
    const float keep_factor = Clamp(1.0f - decay_per_second * delta_seconds, 0.0f, 1.0f);
    return Vector2Scale(velocity, keep_factor);
}

float plib_random_float_range(const float min_value, const float max_value)
{
    const float fraction = (float)GetRandomValue(0, PLIB_RANDOM_RESOLUTION) / (float)PLIB_RANDOM_RESOLUTION;
    return min_value + fraction * (max_value - min_value);
}

bool plib_random_chance(const float probability)
{
    /* The roll stays below 1, so a probability of 1 always succeeds. */
    const float roll = (float)GetRandomValue(0, PLIB_RANDOM_RESOLUTION - 1) / (float)PLIB_RANDOM_RESOLUTION;
    return roll < probability;
}

/** @brief 0 or more, below 1: 24 bits, which a float holds exactly. */
static float random_fraction(uint64_t *const stream)
{
    return (float)(plib_core_get_api()->random_u32(stream) >> 8) / 16777216.0f;
}

float plib_random_float_range_from(uint64_t *const stream, const float min_value, const float max_value)
{
    return min_value + random_fraction(stream) * (max_value - min_value);
}

bool plib_random_chance_from(uint64_t *const stream, const float probability)
{
    return random_fraction(stream) < probability;
}
