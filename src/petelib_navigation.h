/**
 * @file petelib_navigation.h
 * @brief Generic 2D grid navigation and A* pathfinding plugin.
 */

#ifndef PETELIB_NAVIGATION_H
#define PETELIB_NAVIGATION_H

#include <stdbool.h>
#include <stddef.h>

#include "raylib.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_NAVIGATION_PLUGIN_NAME "navigation"
#define PLIB_NAVIGATION_PLUGIN_VERSION 1

    /**
     * @brief Opaque, caller-owned handle.
     *
     * Start with { NULL }, initialize once, and shut down before discarding it.
     */
    typedef struct plib_nav_grid_s
    {
        void *implementation;
    } plib_nav_grid_t;

    typedef struct plib_navigation_api_s
    {
        bool (*grid_init)(plib_nav_grid_t *, int width, int height, float cell_size, float origin_x,
                          float origin_z, int max_expansions);
        void (*grid_shutdown)(plib_nav_grid_t *);
        void (*set_blocked)(plib_nav_grid_t *, int x, int z, bool blocked);
        bool (*build_components)(plib_nav_grid_t *);
        bool (*walkable)(const plib_nav_grid_t *, float x, float z);
        int (*component_at)(const plib_nav_grid_t *, float x, float z);
        int (*component_count)(const plib_nav_grid_t *);
        Vector3 (*nearest_walkable)(const plib_nav_grid_t *, Vector3 point, float max_radius);
        bool (*line_walkable)(const plib_nav_grid_t *, Vector3 from, Vector3 to);
        int (*find_path)(plib_nav_grid_t *, Vector3 from, Vector3 to, Vector3 *out_points,
                         int max_points, bool *out_complete);
        int (*last_expansions)(const plib_nav_grid_t *);
    } plib_navigation_api_t;

    /**
     * @brief Descriptor of the navigation plugin.
     *
     * Add this descriptor to a petelib plugin registry, start the registry, and retrieve its API
     * with `plib_plugin_get_api(..., "navigation", 1)`.
     * @return The plugin descriptor.
     */
    const plib_plugin_desc_t *plib_navigation_plugin_descriptor(void);

#ifdef __cplusplus
}
#endif
#endif
