/**
 * @file petelib_archive_raylib.c
 * @brief Saves and loads raylib's types (see petelib_archive_raylib.h).
 *
 * Based on cereal, Copyright (c) 2014 Randolph Voorhies, Shane Grant, and its C version,
 * Copyright (c) 2026 the cereal C99 port contributors.  BSD 3-Clause licence: see
 * THIRD_PARTY_NOTICES.md.
 */

#include <limits.h>
#include <stddef.h>

#include "petelib_archive_raylib.h"

#define MAX_MIPMAPS 32         /* halving an int more often leaves nothing */
#define MAX_BYTES_PER_PIXEL 16 /* four 32-bit floats */

/** @brief One float field: its name, and where it is in the struct. */
typedef struct float_field_s
{
    const char *name;
    size_t offset;
} float_field_t;

static bool are_arguments_good(const plib_archive_api_t *const api, plib_archive_t *const archive, const void *const value)
{
    if (api == NULL || archive == NULL)
    {
        return false;
    }

    if (value == NULL)
    {
        api->fail(archive, PLIB_ERROR_INVALID_ARGUMENT, "the raylib value is NULL");
        return false;
    }

    return true;
}

/** @brief Saves or loads a struct of floats. */
static plib_result_t visit_floats(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value, const float_field_t *const fields, const size_t count)
{
    if (!are_arguments_good(api, archive, value))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    api->begin_object(archive, name);

    for (size_t index = 0; index < count; ++index)
    {
        api->visit_f32(archive, fields[index].name, (float *)(void *)((unsigned char *)value + fields[index].offset));
    }

    return api->end_object(archive);
}

#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

plib_result_t plib_archive_visit_vector2(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, Vector2 *const value)
{
    static const float_field_t fields[] = { { "x", offsetof(Vector2, x) }, { "y", offsetof(Vector2, y) } };

    return visit_floats(api, archive, name, value, fields, COUNT_OF(fields));
}

plib_result_t plib_archive_visit_vector3(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, Vector3 *const value)
{
    static const float_field_t fields[] = { { "x", offsetof(Vector3, x) }, { "y", offsetof(Vector3, y) }, { "z", offsetof(Vector3, z) } };

    return visit_floats(api, archive, name, value, fields, COUNT_OF(fields));
}

plib_result_t plib_archive_visit_vector4(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, Vector4 *const value)
{
    static const float_field_t fields[] = { { "x", offsetof(Vector4, x) }, { "y", offsetof(Vector4, y) }, { "z", offsetof(Vector4, z) }, { "w", offsetof(Vector4, w) } };

    return visit_floats(api, archive, name, value, fields, COUNT_OF(fields));
}

plib_result_t plib_archive_visit_matrix(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, Matrix *const value)
{
    /* In the order in which raylib declares them. */
    static const float_field_t fields[] = {
        { "m0", offsetof(Matrix, m0) }, { "m4", offsetof(Matrix, m4) }, { "m8", offsetof(Matrix, m8) }, { "m12", offsetof(Matrix, m12) },
        { "m1", offsetof(Matrix, m1) }, { "m5", offsetof(Matrix, m5) }, { "m9", offsetof(Matrix, m9) }, { "m13", offsetof(Matrix, m13) },
        { "m2", offsetof(Matrix, m2) }, { "m6", offsetof(Matrix, m6) }, { "m10", offsetof(Matrix, m10) }, { "m14", offsetof(Matrix, m14) },
        { "m3", offsetof(Matrix, m3) }, { "m7", offsetof(Matrix, m7) }, { "m11", offsetof(Matrix, m11) }, { "m15", offsetof(Matrix, m15) },
    };

    return visit_floats(api, archive, name, value, fields, COUNT_OF(fields));
}

plib_result_t plib_archive_visit_color(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, Color *const value)
{
    if (!are_arguments_good(api, archive, value))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    api->begin_object(archive, name);
    api->visit_u8(archive, "r", &value->r);
    api->visit_u8(archive, "g", &value->g);
    api->visit_u8(archive, "b", &value->b);
    api->visit_u8(archive, "a", &value->a);
    return api->end_object(archive);
}

plib_result_t plib_archive_visit_rectangle(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, Rectangle *const value)
{
    static const float_field_t fields[] = { { "x", offsetof(Rectangle, x) }, { "y", offsetof(Rectangle, y) }, { "width", offsetof(Rectangle, width) }, { "height", offsetof(Rectangle, height) } };

    return visit_floats(api, archive, name, value, fields, COUNT_OF(fields));
}

plib_result_t plib_archive_visit_camera2d(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, Camera2D *const value)
{
    if (!are_arguments_good(api, archive, value))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    api->begin_object(archive, name);
    plib_archive_visit_vector2(api, archive, "offset", &value->offset);
    plib_archive_visit_vector2(api, archive, "target", &value->target);
    api->visit_f32(archive, "rotation", &value->rotation);
    api->visit_f32(archive, "zoom", &value->zoom);
    return api->end_object(archive);
}

plib_result_t plib_archive_visit_camera3d(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, Camera3D *const value)
{
    if (!are_arguments_good(api, archive, value))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    int32_t projection = value->projection;

    api->begin_object(archive, name);
    plib_archive_visit_vector3(api, archive, "position", &value->position);
    plib_archive_visit_vector3(api, archive, "target", &value->target);
    plib_archive_visit_vector3(api, archive, "up", &value->up);
    api->visit_f32(archive, "fovy", &value->fovy);
    api->visit_i32(archive, "projection", &projection);
    value->projection = projection;
    return api->end_object(archive);
}

plib_result_t plib_archive_visit_ray(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, Ray *const value)
{
    if (!are_arguments_good(api, archive, value))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    api->begin_object(archive, name);
    plib_archive_visit_vector3(api, archive, "position", &value->position);
    plib_archive_visit_vector3(api, archive, "direction", &value->direction);
    return api->end_object(archive);
}

plib_result_t plib_archive_visit_bounding_box(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, BoundingBox *const value)
{
    if (!are_arguments_good(api, archive, value))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    api->begin_object(archive, name);
    plib_archive_visit_vector3(api, archive, "min", &value->min);
    plib_archive_visit_vector3(api, archive, "max", &value->max);
    return api->end_object(archive);
}

plib_result_t plib_archive_visit_transform(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, Transform *const value)
{
    if (!are_arguments_good(api, archive, value))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    api->begin_object(archive, name);
    plib_archive_visit_vector3(api, archive, "translation", &value->translation);
    plib_archive_visit_vector4(api, archive, "rotation", &value->rotation);
    plib_archive_visit_vector3(api, archive, "scale", &value->scale);
    return api->end_object(archive);
}

/** @brief The bytes of an image with its mipmaps.  0 when its size or format makes no sense. */
static int get_image_size(const Image *const image)
{
    int width = image->width;
    int height = image->height;
    long long total = 0;

    /* raylib multiplies these as int, so a damaged size must not get that far. */
    if (width <= 0 || height <= 0 || image->mipmaps <= 0 || image->mipmaps > MAX_MIPMAPS || (long long)width * height > INT_MAX / MAX_BYTES_PER_PIXEL)
    {
        return 0;
    }

    for (int level = 0; level < image->mipmaps; ++level)
    {
        const int size = GetPixelDataSize(width, height, image->format);

        if (size <= 0)
        {
            return 0;
        }

        total += size;
        width = (width > 1) ? width / 2 : 1;
        height = (height > 1) ? height / 2 : 1;
    }

    return (total <= INT_MAX) ? (int)total : 0;
}

plib_result_t plib_archive_visit_image(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, Image *const value)
{
    if (!are_arguments_good(api, archive, value))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const bool is_loading = api->is_loading(archive);
    Image image = is_loading ? (Image){ 0 } : *value;
    int32_t width = image.width;
    int32_t height = image.height;
    int32_t mipmaps = image.mipmaps;
    int32_t format = image.format;

    api->begin_object(archive, name);
    api->visit_i32(archive, "width", &width);
    api->visit_i32(archive, "height", &height);
    api->visit_i32(archive, "mipmaps", &mipmaps);

    if (api->visit_i32(archive, "format", &format) == PLIB_OK)
    {
        image.width = width;
        image.height = height;
        image.mipmaps = mipmaps;
        image.format = format;

        /* An Image of zeros is fine too. */
        const int size = get_image_size(&image);
        const bool has_pixels = is_loading ? (width != 0 || height != 0) : image.data != NULL;

        if (has_pixels && size == 0)
        {
            api->fail(archive, is_loading ? PLIB_ERROR_CORRUPT_DATA : PLIB_ERROR_INVALID_ARGUMENT, "an image has an impossible size, format or number of mipmaps");
        }
        else if (has_pixels && is_loading)
        {
            image.data = MemAlloc((unsigned int)size);

            if (image.data == NULL)
            {
                api->fail(archive, PLIB_ERROR_OUT_OF_MEMORY, "out of memory for an image");
            }
        }

        api->visit_bytes(archive, "data", image.data, has_pixels ? (size_t)size : 0);
    }

    const plib_result_t result = api->end_object(archive);

    if (is_loading)
    {
        if (result != PLIB_OK)
        {
            MemFree(image.data);
            image = (Image){ 0 };
        }

        *value = image;
    }

    return result;
}

/* ========================================================================== */
/* The same, for arrays, pointers and files                                   */
/* ========================================================================== */

#define DEFINE_VISIT_ANY(suffix, type)                                                                                                                     \
    static plib_result_t visit_any_##suffix(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value) \
    {                                                                                                                                                      \
        return plib_archive_visit_##suffix(api, archive, name, (type *)value);                                                                             \
    }

DEFINE_VISIT_ANY(vector2, Vector2)
DEFINE_VISIT_ANY(vector3, Vector3)
DEFINE_VISIT_ANY(vector4, Vector4)
DEFINE_VISIT_ANY(matrix, Matrix)
DEFINE_VISIT_ANY(color, Color)
DEFINE_VISIT_ANY(rectangle, Rectangle)
DEFINE_VISIT_ANY(camera2d, Camera2D)
DEFINE_VISIT_ANY(camera3d, Camera3D)
DEFINE_VISIT_ANY(ray, Ray)
DEFINE_VISIT_ANY(bounding_box, BoundingBox)
DEFINE_VISIT_ANY(transform, Transform)
DEFINE_VISIT_ANY(image, Image)

const plib_archive_type_t *plib_archive_raylib_get_type(const plib_archive_raylib_t type)
{
#define RAYLIB_TYPE(suffix, type) { sizeof(plib_archive_type_t), #type, sizeof(type), visit_any_##suffix }

    static const plib_archive_type_t types[] = {
        [PLIB_ARCHIVE_RAYLIB_VECTOR2] = RAYLIB_TYPE(vector2, Vector2),
        [PLIB_ARCHIVE_RAYLIB_VECTOR3] = RAYLIB_TYPE(vector3, Vector3),
        [PLIB_ARCHIVE_RAYLIB_VECTOR4] = RAYLIB_TYPE(vector4, Vector4),
        [PLIB_ARCHIVE_RAYLIB_MATRIX] = RAYLIB_TYPE(matrix, Matrix),
        [PLIB_ARCHIVE_RAYLIB_COLOR] = RAYLIB_TYPE(color, Color),
        [PLIB_ARCHIVE_RAYLIB_RECTANGLE] = RAYLIB_TYPE(rectangle, Rectangle),
        [PLIB_ARCHIVE_RAYLIB_CAMERA2D] = RAYLIB_TYPE(camera2d, Camera2D),
        [PLIB_ARCHIVE_RAYLIB_CAMERA3D] = RAYLIB_TYPE(camera3d, Camera3D),
        [PLIB_ARCHIVE_RAYLIB_RAY] = RAYLIB_TYPE(ray, Ray),
        [PLIB_ARCHIVE_RAYLIB_BOUNDING_BOX] = RAYLIB_TYPE(bounding_box, BoundingBox),
        [PLIB_ARCHIVE_RAYLIB_TRANSFORM] = RAYLIB_TYPE(transform, Transform),
        [PLIB_ARCHIVE_RAYLIB_IMAGE] = RAYLIB_TYPE(image, Image),
    };

#undef RAYLIB_TYPE

    return ((int)type >= 0 && (size_t)type < COUNT_OF(types)) ? &types[type] : NULL;
}
