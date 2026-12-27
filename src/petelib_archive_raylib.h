/**
 * @file petelib_archive_raylib.h
 * @brief Saves and loads raylib's types with petelib_archive_api.h.
 *
 * Plain functions without shared data, so not a plugin.  `api` is the table that
 * the archive came from.  Threads are as for the archive.
 *
 * What lives on the graphics card or in the sound system (Texture2D, Model, Sound)
 * can't be saved.  Save the path of its file, or an Image, and load it again.
 */

#ifndef PETELIB_ARCHIVE_RAYLIB_H
#define PETELIB_ARCHIVE_RAYLIB_H

#include "raylib.h"

#include "petelib_archive_api.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** @brief raylib's types, for arrays, pointers and files. */
    typedef enum plib_archive_raylib_e
    {
        PLIB_ARCHIVE_RAYLIB_VECTOR2 = 0,
        PLIB_ARCHIVE_RAYLIB_VECTOR3,
        PLIB_ARCHIVE_RAYLIB_VECTOR4, /**< Quaternion too */
        PLIB_ARCHIVE_RAYLIB_MATRIX,
        PLIB_ARCHIVE_RAYLIB_COLOR,
        PLIB_ARCHIVE_RAYLIB_RECTANGLE,
        PLIB_ARCHIVE_RAYLIB_CAMERA2D,
        PLIB_ARCHIVE_RAYLIB_CAMERA3D, /**< Camera too */
        PLIB_ARCHIVE_RAYLIB_RAY,
        PLIB_ARCHIVE_RAYLIB_BOUNDING_BOX,
        PLIB_ARCHIVE_RAYLIB_TRANSFORM,
        PLIB_ARCHIVE_RAYLIB_IMAGE
    } plib_archive_raylib_t;

    /** @brief Describes one of raylib's types.  NULL for an unknown one. */
    const plib_archive_type_t *plib_archive_raylib_get_type(plib_archive_raylib_t type);

    plib_result_t plib_archive_visit_vector2(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, Vector2 *value);
    plib_result_t plib_archive_visit_vector3(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, Vector3 *value);
    /** @brief Also for a Quaternion, which is the same type. */
    plib_result_t plib_archive_visit_vector4(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, Vector4 *value);
    plib_result_t plib_archive_visit_matrix(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, Matrix *value);
    plib_result_t plib_archive_visit_color(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, Color *value);
    plib_result_t plib_archive_visit_rectangle(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, Rectangle *value);
    plib_result_t plib_archive_visit_camera2d(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, Camera2D *value);
    /** @brief Also for a Camera, which is the same type. */
    plib_result_t plib_archive_visit_camera3d(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, Camera3D *value);
    plib_result_t plib_archive_visit_ray(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, Ray *value);
    plib_result_t plib_archive_visit_bounding_box(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, BoundingBox *value);
    plib_result_t plib_archive_visit_transform(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, Transform *value);
    /**
     * @brief The pixels and all mipmaps of an Image, in any pixel format.
     *
     * Loading doesn't free the pixels that `value` had.  Free the new ones with UnloadImage, not
     * with the core.  After an error there are none.
     */
    plib_result_t plib_archive_visit_image(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, Image *value);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_ARCHIVE_RAYLIB_H */
