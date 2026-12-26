/**
 * @file petelib_navigation_v1.c
 * @brief Version 1 of navigation, as a thin layer over version 2.
 */

#include "petelib_navigation.h"
#include "petelib_navigation_v1.h"

/* Paths are written straight into the caller's Vector3 array. */
typedef char vector3_layout_check_t[(sizeof(Vector3) == sizeof(plib_vec3_t) &&
                                     offsetof(Vector3, y) == offsetof(plib_vec3_t, y) &&
                                     offsetof(Vector3, z) == offsetof(plib_vec3_t, z)) ? 1 : -1];

static const plib_navigation_api_v2_t *v2(void)
{
    return plib_navigation_get_api_v2();
}

static plib_navigation_grid_t *get_grid(const plib_nav_grid_t *const grid)
{
    return (grid != NULL) ? (plib_navigation_grid_t *)grid->implementation : NULL;
}

static plib_vec3_t from_vector3(const Vector3 vector)
{
    return (plib_vec3_t){ vector.x, vector.y, vector.z };
}

static bool grid_init(plib_nav_grid_t *const grid, const int width, const int height, const float cell_size, const float origin_x, const float origin_z, const int max_expansions)
{
    /* 0 meant "refuse" here, and means "no limit" in version 2. */
    if (grid == NULL || max_expansions <= 0)
    {
        return false;
    }

    const plib_navigation_grid_config_t config = {
        .struct_size = sizeof(config),
        .width = width,
        .height = height,
        .cell_size = cell_size,
        .origin_x = origin_x,
        .origin_z = origin_z,
        .max_expansions = max_expansions,
    };
    plib_navigation_grid_t *created = NULL;
    const plib_result_t result = v2()->grid_create(plib_core_get_api(), &config, &created);

    grid->implementation = created;
    return result == PLIB_OK;
}

static void grid_shutdown(plib_nav_grid_t *const grid)
{
    if (grid != NULL)
    {
        v2()->grid_destroy(get_grid(grid));

        grid->implementation = NULL;
    }
}

static void set_blocked(plib_nav_grid_t *const grid, const int x, const int z, const bool blocked)
{
    v2()->grid_set_blocked(get_grid(grid), x, z, blocked);
}

static bool build_components(plib_nav_grid_t *const grid)
{
    return v2()->grid_build_regions(get_grid(grid)) == PLIB_OK;
}

static bool walkable(const plib_nav_grid_t *const grid, const float x, const float z)
{
    return v2()->is_walkable(get_grid(grid), x, z);
}

static int component_at(const plib_nav_grid_t *const grid, const float x, const float z)
{
    return v2()->get_region(get_grid(grid), x, z);
}

static int component_count(const plib_nav_grid_t *const grid)
{
    return v2()->get_region_count(get_grid(grid));
}

static Vector3 nearest_walkable(const plib_nav_grid_t *const grid, const Vector3 point, const float max_radius)
{
    plib_vec3_t found = from_vector3(point);

    v2()->find_nearest_walkable(get_grid(grid), found, max_radius, &found);
    return (Vector3){ found.x, found.y, found.z };
}

static bool line_walkable(const plib_nav_grid_t *const grid, const Vector3 from, const Vector3 to)
{
    return v2()->is_line_walkable(get_grid(grid), from_vector3(from), from_vector3(to));
}

static int find_path(plib_nav_grid_t *const grid, const Vector3 from, const Vector3 to, Vector3 *const out_points, const int max_points, bool *const out_complete)
{
    plib_navigation_path_t path = { .points = (plib_vec3_t *)(void *)out_points, .capacity = max_points };

    v2()->find_path(get_grid(grid), from_vector3(from), from_vector3(to), &path);

    if (out_complete != NULL)
    {
        *out_complete = path.is_complete;
    }

    return path.count;
}

static int last_expansions(const plib_nav_grid_t *const grid)
{
    return v2()->get_last_expansions(get_grid(grid));
}

static const plib_navigation_api_t navigation_api = {
    grid_init,     grid_shutdown, set_blocked,     build_components,
    walkable,      component_at,  component_count, nearest_walkable,
    line_walkable, find_path,     last_expansions
};

static const plib_plugin_desc_t navigation_desc = {
    .abi_version = PLIB_PLUGIN_ABI_VERSION,
    .name = PLIB_NAVIGATION_PLUGIN_NAME,
    .version = PLIB_NAVIGATION_PLUGIN_VERSION,
    .api = &navigation_api,
};

const plib_plugin_desc_t *plib_navigation_plugin_descriptor(void)
{
    return &navigation_desc;
}
