/**
 * @file test_navigation.c
 * @brief Checks for petelib's grid navigation plugin.
 *
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_test_navigation. Exits
 * with 0 when every check passes.
 */

#include <stdio.h>

#include "petelib.h"

#define GRID_SIZE 10
#define WALL_X 5
#define MAX_POINTS 32
#define MAZE_SIZE 140
#define MAZE_MAX_POINTS 1024

static int checks_run = 0;
static int checks_failed = 0;

static const Vector3 west = {0.5f, 0.0f, 0.5f};
static const Vector3 east = {9.5f, 0.0f, 0.5f};

/** @brief Is there a complete path from west to east that ends on east? */
static bool can_cross(const plib_navigation_api_t *const api, plib_nav_grid_t *const grid)
{
    Vector3 points[MAX_POINTS];
    bool complete = false;
    const int count = api->find_path(grid, west, east, points, MAX_POINTS, &complete);
    return count > 0 && complete && points[count - 1].x == east.x && points[count - 1].z == east.z;
}

/** @brief Searches keep working when the components are rebuilt between them. */
static void test_path_after_rebuild(const plib_navigation_api_t *const api)
{
    printf("path after rebuild\n");

    plib_nav_grid_t grid = {NULL};
    const bool ready = api->grid_init(&grid, GRID_SIZE, GRID_SIZE, 1.0f, 0.0f, 0.0f, 1000);

    CHECK(ready);

    if (!ready)
    {
        return;
    }

    /* A wall with a gap at the far end, so crossing needs a real search. */
    for (int z = 0; z < GRID_SIZE - 1; ++z)
    {
        api->set_blocked(&grid, WALL_X, z, true);
    }

    CHECK(api->build_components(&grid));
    CHECK(api->component_count(&grid) == 1);
    CHECK(!api->line_walkable(&grid, west, east));
    CHECK(can_cross(api, &grid));

    /* The first search after a rebuild must not see the old search's marks. */
    CHECK(api->build_components(&grid));
    CHECK(can_cross(api, &grid));
    CHECK(can_cross(api, &grid));

    /* Closing the gap splits the grid; opening it joins the halves again. */
    api->set_blocked(&grid, WALL_X, GRID_SIZE - 1, true);
    CHECK(api->build_components(&grid));
    CHECK(api->component_count(&grid) == 2);
    CHECK(!can_cross(api, &grid));

    api->set_blocked(&grid, WALL_X, GRID_SIZE - 1, false);
    CHECK(api->build_components(&grid));
    CHECK(can_cross(api, &grid));

    api->grid_shutdown(&grid);
}

/**
 * @brief A one-lane maze whose only route is longer than 8192 cells.
 *
 * Every odd row is a wall with one gap, at alternating ends.
 */
static void test_long_path(const plib_navigation_api_t *const api)
{
    printf("long path\n");

    plib_nav_grid_t grid = {NULL};
    const bool ready = api->grid_init(&grid, MAZE_SIZE, MAZE_SIZE, 1.0f, 0.0f, 0.0f, MAZE_SIZE * MAZE_SIZE);

    CHECK(ready);

    if (!ready)
    {
        return;
    }

    for (int z = 1; z < MAZE_SIZE; z += 2)
    {
        const int gap_x = (z / 2) % 2 == 0 ? MAZE_SIZE - 1 : 0;

        for (int x = 0; x < MAZE_SIZE; ++x)
        {
            api->set_blocked(&grid, x, z, x != gap_x);
        }
    }

    CHECK(api->build_components(&grid));
    CHECK(api->component_count(&grid) == 1);

    static Vector3 points[MAZE_MAX_POINTS];
    const Vector3 start = {0.5f, 0.0f, 0.5f};
    const Vector3 goal = {0.5f, 0.0f, (float)MAZE_SIZE - 1.5f};
    bool complete = false;
    const int count = api->find_path(&grid, start, goal, points, MAZE_MAX_POINTS, &complete);

    CHECK(count > 0 && complete);
    CHECK(count > 0 && points[count - 1].x == goal.x && points[count - 1].z == goal.z);

    /* Every leg can be walked, so no part of the route was skipped. */
    Vector3 from = start;
    bool walkable = count > 0;

    for (int index = 0; index < count; ++index)
    {
        walkable = walkable && api->line_walkable(&grid, from, points[index]);
        from = points[index];
    }

    CHECK(walkable);

    /* Running out of room for waypoints is reported, not hidden. */
    CHECK(api->find_path(&grid, start, goal, points, 3, &complete) == 3 && !complete);

    api->grid_shutdown(&grid);
}

int main(void)
{
    const plib_plugin_desc_t *const desc = plib_navigation_plugin_descriptor();

    test_path_after_rebuild((const plib_navigation_api_t *)desc->api);
    test_long_path((const plib_navigation_api_t *)desc->api);

    printf("%d checks, %d failed\n", checks_run, checks_failed);
    return checks_failed == 0 ? 0 : 1;
}
