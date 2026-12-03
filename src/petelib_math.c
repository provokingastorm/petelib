/*
 * petelib_math.c - small vector helpers on top of raymath.
 */

#include <math.h>

#include "petelib_math.h"
#include "raymath.h"

#define PL_SMALL_LENGTH_EPSILON 0.0001f

Vector2 pl_vector2_from_angle(const float angle_radians)
{
    return (Vector2)
    {
        cosf(angle_radians), sinf(angle_radians)
    }
    ;
}

Vector2 pl_vector2_perpendicular(const Vector2 direction)
{
    return (Vector2)
    {
        -direction.y, direction.x
    }
    ;
}

Vector2 pl_vector2_safe_normalize(const Vector2 vector)
{
    const float length = Vector2Length(vector);
    if (length < PL_SMALL_LENGTH_EPSILON)
    {
        return (Vector2)
        {
            0.0f, 0.0f
        }
        ;
    }
    return Vector2Scale(vector, 1.0f / length);
}

Vector2 pl_decay_velocity(const Vector2 velocity, const float decay_per_second,
                          const float delta_seconds)
{
    const float keep_factor = Clamp(1.0f - decay_per_second * delta_seconds, 0.0f, 1.0f);
    return Vector2Scale(velocity, keep_factor);
}
