/**
 * @file petelib_navigation_v1.h
 * @brief Version 1 of grid navigation, kept so existing games still compile.
 *
 * Deprecated: new code should use petelib_navigation.h (version 2), which
 * tells its errors apart.  docs/interface-rules.md lists what replaces what.
 * Included by petelib_navigation.h.
 */

#ifndef PETELIB_NAVIGATION_V1_H
#define PETELIB_NAVIGATION_V1_H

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

    /** @brief Function table of the navigation plugin. */
    typedef struct plib_navigation_api_s
    {
        /**
         * @brief Allocates a grid with every cell open.
         *
         * The first argument is the grid to initialize.  `width` and `height` are in cells,
         * `cell_size` is a cell's side in world units, and (`origin_x`, `origin_z`) is the grid's
         * minimum corner.  `max_expansions` limits how many cells one path search may visit.
         * @return false on invalid arguments or when out of memory.
         */
        bool (*grid_init)(plib_nav_grid_t *, int width, int height, float cell_size, float origin_x,
                          float origin_z, int max_expansions);
        /** @brief Frees the grid.  Safe on a grid that is not initialized. */
        void (*grid_shutdown)(plib_nav_grid_t *);
        /**
         * @brief Blocks or opens the cell (`x`, `z`).  Cells outside the grid are ignored.
         *
         * Call `build_components` once the changes are done.
         */
        void (*set_blocked)(plib_nav_grid_t *, int x, int z, bool blocked);
        /**
         * @brief Labels the connected regions of open cells (4-way connectivity).
         *
         * `find_path` uses the labels to reject unreachable goals, so call this again after
         * changing blocked cells.
         * @return false if the grid is not initialized.
         */
        bool (*build_components)(plib_nav_grid_t *);
        /** @brief Is the world position inside the grid and on an open cell? */
        bool (*walkable)(const plib_nav_grid_t *, float x, float z);
        /**
         * @brief Region label at a world position.
         * @return 1 .. `component_count`, or 0 when blocked, outside the grid or not built yet.
         */
        int (*component_at)(const plib_nav_grid_t *, float x, float z);
        /** @brief Number of regions found by the last `build_components`. */
        int (*component_count)(const plib_nav_grid_t *);
        /**
         * @brief Moves a point to a nearby open cell.
         *
         * Searches outwards about `max_radius` world units.
         * @return The cell's center at the height of `point`, or `point` itself when it is already
         *     walkable or nothing was found.
         */
        Vector3 (*nearest_walkable)(const plib_nav_grid_t *, Vector3 point, float max_radius);
        /**
         * @brief Is the straight line between two points walkable?
         *
         * Samples the line every 0.4 cells or less, so it can miss a blocked corner that the line
         * only clips.
         */
        bool (*line_walkable)(const plib_nav_grid_t *, Vector3 from, Vector3 to);
        /**
         * @brief Finds a smoothed path with A* (8-way, never cutting blocked corners).
         *
         * An endpoint on a blocked cell is moved to an open cell nearby.  `out_points` receives up
         * to `max_points` waypoints, without the starting point.  `out_complete` may be NULL; it
         * is set to false when the path stops short of the goal, because the search limit or
         * `max_points` was reached.
         * @return The number of waypoints written; 0 when there is no path.
         */
        int (*find_path)(plib_nav_grid_t *, Vector3 from, Vector3 to, Vector3 *out_points,
                         int max_points, bool *out_complete);
        /**
         * @brief Cells visited by the last A* search.  Straight-line paths need no search and
         * leave it unchanged.
         */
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
