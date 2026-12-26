/**
 * @file petelib_navigation.h
 * @brief Grid navigation: blocked cells, regions and A* paths.  Version 2.
 *
 * The first module written to docs/interface-rules.md: results instead of
 * silence, memory from the core, and no raylib types.
 *
 * @code{.c}
 * const plib_navigation_api_v2_t *navigation = plib_navigation_get_api_v2();
 *
 * plib_navigation_grid_config_t config = {
 *     .struct_size = sizeof(config), .width = 64, .height = 64, .cell_size = 1.0f,
 * };
 * plib_navigation_grid_t *grid = NULL;
 *
 * if (navigation->grid_create(plib_core_get_api(), &config, &grid) != PLIB_OK) { ...error... }
 *
 * navigation->grid_set_blocked(grid, 3, 5, true);
 * navigation->grid_build_regions(grid);
 *
 * plib_vec3_t points[32];
 * plib_navigation_path_t path = { .points = points, .capacity = 32 };
 *
 * if (navigation->find_path(grid, from, to, &path) == PLIB_OK) { ...path.count points... }
 *
 * navigation->grid_destroy(grid);
 * @endcode
 *
 * Version 1 is still here for existing games (petelib_navigation_v1.h).
 * Define PETELIB_NO_DEPRECATED to leave it, and raylib.h with it, out.
 *
 * @par Threads
 * One thread per grid.  Creating and destroying grids uses the core's memory,
 * so only on the main thread.
 *
 * @note This module does not depend on raylib.
 */

#ifndef PETELIB_NAVIGATION_H
#define PETELIB_NAVIGATION_H

#include <stdbool.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_NAVIGATION_API_NAME "plib.navigation" /**< for find_api */
#define PLIB_NAVIGATION_API_MAJOR 2
#define PLIB_NAVIGATION_API_MINOR 1

#define PLIB_NAVIGATION_MAX_COST 1000.0f /**< highest cost of a cell */

    /** @brief A grid of open and blocked cells on the ground (x, z). */
    typedef struct plib_navigation_grid_s plib_navigation_grid_t;

    typedef struct plib_navigation_grid_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_navigation_grid_config_t) */
        int32_t width;        /**< cells along x */
        int32_t height;       /**< cells along z */
        float cell_size;      /**< side of a cell in world units */
        float origin_x;       /**< the grid's minimum corner */
        float origin_z;
        int32_t max_expansions; /**< most cells one search may visit; 0 for no limit */
    } plib_navigation_grid_config_t;

    /** @brief Where find_path writes a path.  Set `points` and `capacity` first. */
    typedef struct plib_navigation_path_s
    {
        plib_vec3_t *points; /**< the caller's buffer */
        int32_t capacity;    /**< points that fit in it */
        int32_t count;       /**< points written, without the starting point */
        bool is_complete;    /**< false: the path stops short of the goal */
    } plib_navigation_path_t;

    /** @brief The module's function table.  Minor versions only add to the end. */
    typedef struct plib_navigation_api_v2_s
    {
        uint32_t struct_size;

        /**
         * @brief Creates a grid with every cell open.
         *
         * The grid keeps `core` and takes all of its memory from it here; searches allocate
         * nothing.
         * @return PLIB_ERROR_INVALID_ARGUMENT, PLIB_ERROR_CAPACITY (too many cells) or
         *     PLIB_ERROR_OUT_OF_MEMORY, with `*out_grid` set to NULL.
         */
        plib_result_t (*grid_create)(const plib_core_api_t *core, const plib_navigation_grid_config_t *config,
                                     plib_navigation_grid_t **out_grid);
        /** @brief Destroys a grid.  NULL is allowed. */
        void (*grid_destroy)(plib_navigation_grid_t *grid);
        /**
         * @brief Blocks or opens the cell (`x`, `z`).
         *
         * Call `grid_build_regions` once the changes are done.
         * @return PLIB_ERROR_INVALID_ARGUMENT outside the grid.
         */
        plib_result_t (*grid_set_blocked)(plib_navigation_grid_t *grid, int32_t x, int32_t z, bool is_blocked);
        /**
         * @brief Labels the regions of open cells that touch along an edge.
         *
         * `find_path` uses the labels to turn unreachable goals down at once, so call this again
         * after changing blocked cells.
         */
        plib_result_t (*grid_build_regions)(plib_navigation_grid_t *grid);
        /** @brief Is the world position inside the grid and on an open cell? */
        bool (*is_walkable)(const plib_navigation_grid_t *grid, float x, float z);
        /**
         * @brief The region at a world position.
         * @return 1 .. `get_region_count`, or 0 when blocked, outside the grid or not built yet.
         */
        int32_t (*get_region)(const plib_navigation_grid_t *grid, float x, float z);
        /** @brief Number of regions found by the last `grid_build_regions`. */
        int32_t (*get_region_count)(const plib_navigation_grid_t *grid);
        /**
         * @brief Finds an open cell near a point, up to about `max_radius` world units away.
         *
         * `out_point` receives `point` itself when it is already walkable, and otherwise the
         * cell's center at the height of `point`.
         * @return PLIB_ERROR_NOT_FOUND when there is none; `out_point` is then `point`.
         */
        plib_result_t (*find_nearest_walkable)(const plib_navigation_grid_t *grid, plib_vec3_t point,
                                               float max_radius, plib_vec3_t *out_point);
        /**
         * @brief Is the straight line between two points walkable?
         *
         * Samples the line every 0.4 cells or less, so it can miss a blocked corner that the line
         * only clips.
         */
        bool (*is_line_walkable)(const plib_navigation_grid_t *grid, plib_vec3_t from, plib_vec3_t to);
        /**
         * @brief Finds a smoothed path with A* (8 directions, never cutting blocked corners).
         *
         * An end on a blocked cell is moved to an open cell nearby.
         * @return PLIB_OK, also when the search limit was reached and the path only gets closer
         *     (`is_complete` is then false).  PLIB_ERROR_NOT_FOUND when there is no way, or both
         *     ends share a cell without a clear line between them.  PLIB_ERROR_CAPACITY when the
         *     path has more points than fit: the ones written are its start.
         */
        plib_result_t (*find_path)(plib_navigation_grid_t *grid, plib_vec3_t from, plib_vec3_t to,
                                   plib_navigation_path_t *out_path);
        /**
         * @brief Cells visited by the last A* search.  Straight paths need no search and leave it
         * unchanged.
         */
        int32_t (*get_last_expansions)(const plib_navigation_grid_t *grid);

        /* Since version 2.1. */

        /**
         * @brief Makes a cell slow or unpleasant to cross, for example mud, water or danger.
         *
         * A cell costs 1 at first.  Crossing one that costs 3 is like crossing three open cells.
         * `grid_build_regions` isn't needed afterwards, and `is_line_walkable` ignores costs.
         * @param cost 1 to #PLIB_NAVIGATION_MAX_COST.  To make a road, raise everything else.
         */
        plib_result_t (*grid_set_cost)(plib_navigation_grid_t *grid, int32_t x, int32_t z, float cost);
        /** @brief The cost at a world position; 0 outside the grid. */
        float (*get_cost)(const plib_navigation_grid_t *grid, float x, float z);
    } plib_navigation_api_v2_t;

    /**
     * @brief The module's function table, for programs that link it in.
     *
     * To let plugins find it: plib_core_publish_api(PLIB_NAVIGATION_API_NAME,
     * PLIB_NAVIGATION_API_MAJOR, PLIB_NAVIGATION_API_MINOR, plib_navigation_get_api_v2()).
     * @return The table.  Never NULL.
     */
    const plib_navigation_api_v2_t *plib_navigation_get_api_v2(void);

    /**
     * @brief Navigation as a plugin called PLIB_NAVIGATION_API_NAME, for plib_plugin_add_static_v2.
     *
     * Other plugins can then require it and find it with context->find_api.
     * @return The descriptor.
     */
    const plib_plugin_desc_v2_t *plib_navigation_get_plugin_desc_v2(void);

#ifdef __cplusplus
}
#endif

#ifndef PETELIB_NO_DEPRECATED
#include "petelib_navigation_v1.h"
#endif

#endif /* PETELIB_NAVIGATION_H */
