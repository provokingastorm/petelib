/* Generic 2D grid navigation and A* pathfinding plugin. */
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

#define PL_NAVIGATION_PLUGIN_NAME "navigation"
#define PL_NAVIGATION_PLUGIN_VERSION 1

    /* Opaque, caller-owned handle. Start with { NULL }, initialize once, and
     * shut down before discarding it. */
    typedef struct pl_nav_grid_s
    {
        void *implementation;
    }
    pl_nav_grid_t;

    typedef struct pl_navigation_api_s
    {
        bool (*grid_init)(pl_nav_grid_t *, int width, int height, float cell_size, float origin_x,
                          float origin_z, int max_expansions);
        void (*grid_shutdown)(pl_nav_grid_t *);
        void (*set_blocked)(pl_nav_grid_t *, int x, int z, bool blocked);
        bool (*build_components)(pl_nav_grid_t *);
        bool (*walkable)(const pl_nav_grid_t *, float x, float z);
        int (*component_at)(const pl_nav_grid_t *, float x, float z);
        int (*component_count)(const pl_nav_grid_t *);
        Vector3 (*nearest_walkable)(const pl_nav_grid_t *, Vector3 point, float max_radius);
        bool (*line_walkable)(const pl_nav_grid_t *, Vector3 from, Vector3 to);
        int (*find_path)(pl_nav_grid_t *, Vector3 from, Vector3 to, Vector3 *out_points,
                         int max_points, bool *out_complete);
        int (*last_expansions)(const pl_nav_grid_t *);
    }
    pl_navigation_api_t;

    /* Add this descriptor to a petelib plugin registry, start the registry, and
     * retrieve its API with pl_plugin_get_api(..., "navigation", 1). */
    const pl_plugin_desc_t *pl_navigation_plugin_descriptor(void);

#ifdef __cplusplus
}
#endif
#endif
