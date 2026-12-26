/**
 * @file test_navigation.c
 * @brief Checks for petelib's grid navigation: version 1, which runs on top of
 * version 2, and what is new in version 2.
 *
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_test_navigation. Exits
 * with 0 when every check passes.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "check.h"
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

/* ======================================================================== */
/* Version 2                                                                */
/* ======================================================================== */

/** @brief An allocator that fails once `allowed` runs out. */
typedef struct test_host_s
{
    int allowed;
    int errors;
} test_host_t;

static void *host_allocate(void *const user, const size_t size)
{
    test_host_t *const host = (test_host_t *)user;

    if (host->allowed <= 0)
    {
        return NULL;
    }

    host->allowed -= 1;
    return malloc(size);
}

static void host_release(void *const user, void *const memory)
{
    (void)user;
    free(memory);
}

static void host_log(void *const user, const plib_log_level_t level, const char *const module, const char *const message)
{
    (void)module;
    (void)message;
    ((test_host_t *)user)->errors += level == PLIB_LOG_ERROR;
}

static void use_test_host(test_host_t *const host)
{
    const plib_core_config_t config = {
        .struct_size = sizeof(config),
        .user = host,
        .allocate = host_allocate,
        .release = host_release,
        .log = host_log,
    };

    CHECK(plib_core_init(&config) == PLIB_OK);
}

static plib_navigation_grid_config_t make_grid_config(const int width, const int height)
{
    const plib_navigation_grid_config_t config = { .struct_size = sizeof(config), .width = width, .height = height, .cell_size = 1.0f };

    return config;
}

/** @brief Running out of memory at any point is reported, and nothing stays behind. */
static void test_v2_out_of_memory(const plib_navigation_api_v2_t *const api)
{
    printf("v2 out of memory\n");

    const plib_navigation_grid_config_t config = make_grid_config(8, 8);
    test_host_t host = { 0, 0 };
    plib_core_memory_stats_t stats;
    int failures = 0;

    use_test_host(&host);

    for (int allowed = 0; allowed < 100; ++allowed)
    {
        plib_navigation_grid_t *grid = NULL;

        host.allowed = allowed;

        const plib_result_t result = api->grid_create(plib_core_get_api(), &config, &grid);

        if (result == PLIB_OK)
        {
            api->grid_destroy(grid);
            break;
        }

        failures += 1;
        CHECK(result == PLIB_ERROR_OUT_OF_MEMORY && grid == NULL);
    }

    plib_core_get_memory_stats(&stats, NULL);
    CHECK(failures > 1 && failures < 100);
    CHECK(host.errors == failures);
    CHECK(stats.peak_bytes > 0); /* it really came from the core */
    CHECK(plib_core_shutdown() == 0);
}

static void test_v2_bad_arguments(const plib_navigation_api_v2_t *const api)
{
    printf("v2 bad arguments\n");

    const plib_core_api_t *const core = plib_core_get_api();
    test_host_t host = { 100, 0 };
    plib_navigation_grid_t *grid = NULL;
    plib_navigation_grid_config_t config = make_grid_config(4, 4);

    use_test_host(&host);

    CHECK(api->grid_create(NULL, &config, &grid) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->grid_create(core, NULL, &grid) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->grid_create(core, &config, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    config.struct_size = 0;
    CHECK(api->grid_create(core, &config, &grid) == PLIB_ERROR_INVALID_ARGUMENT);
    config = make_grid_config(0, 4);
    CHECK(api->grid_create(core, &config, &grid) == PLIB_ERROR_INVALID_ARGUMENT);
    config = make_grid_config(4, 4);
    config.cell_size = NAN;
    CHECK(api->grid_create(core, &config, &grid) == PLIB_ERROR_INVALID_ARGUMENT);
    config = make_grid_config(100000, 100000);
    CHECK(api->grid_create(core, &config, &grid) == PLIB_ERROR_CAPACITY);
    CHECK(grid == NULL);

    /* Without a grid. */
    const plib_vec3_t origin = { 0.0f, 0.0f, 0.0f };
    plib_vec3_t point = { 1.0f, 2.0f, 3.0f };
    plib_navigation_path_t path = { .points = &point, .capacity = 1 };

    CHECK(api->grid_set_blocked(NULL, 0, 0, true) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->grid_build_regions(NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(!api->is_walkable(NULL, 0.0f, 0.0f) && api->get_region(NULL, 0.0f, 0.0f) == 0);
    CHECK(api->get_region_count(NULL) == 0 && api->get_last_expansions(NULL) == 0);
    CHECK(!api->is_line_walkable(NULL, origin, origin));
    CHECK(api->find_nearest_walkable(NULL, origin, 1.0f, &point) == PLIB_ERROR_INVALID_ARGUMENT && point.x == 0.0f);
    CHECK(api->find_path(NULL, origin, origin, &path) == PLIB_ERROR_INVALID_ARGUMENT);
    api->grid_destroy(NULL);

    config = make_grid_config(4, 4);
    CHECK(api->grid_create(core, &config, &grid) == PLIB_OK);
    CHECK(api->grid_set_blocked(grid, 4, 0, true) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->grid_set_blocked(grid, 0, -1, true) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->find_path(grid, origin, origin, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    path.capacity = 0;
    CHECK(api->find_path(grid, origin, origin, &path) == PLIB_ERROR_INVALID_ARGUMENT);
    api->grid_destroy(grid);
    CHECK(plib_core_shutdown() == 0);
}

/** @brief The answers version 1 could not tell apart. */
static void test_v2_path_results(const plib_navigation_api_v2_t *const api)
{
    printf("v2 path results\n");

    plib_navigation_grid_config_t config = make_grid_config(GRID_SIZE, GRID_SIZE);
    const plib_vec3_t from = { 0.5f, 7.0f, 0.5f };
    const plib_vec3_t to = { 9.5f, 0.0f, 0.5f };
    plib_navigation_grid_t *grid = NULL;
    plib_vec3_t points[MAX_POINTS];
    plib_navigation_path_t path = { .points = points, .capacity = MAX_POINTS };

    CHECK(api->grid_create(plib_core_get_api(), &config, &grid) == PLIB_OK);

    if (grid == NULL)
    {
        return;
    }

    for (int z = 0; z < GRID_SIZE - 1; ++z)
    {
        api->grid_set_blocked(grid, WALL_X, z, true);
    }

    CHECK(api->grid_build_regions(grid) == PLIB_OK);
    CHECK(api->find_path(grid, from, to, &path) == PLIB_OK);
    CHECK(path.is_complete && path.count > 1 && path.points[path.count - 1].x == to.x);
    CHECK(path.points[0].y == from.y);

    /* No room. */
    path.capacity = 1;
    CHECK(api->find_path(grid, from, to, &path) == PLIB_ERROR_CAPACITY);
    CHECK(path.count == 1 && !path.is_complete);
    path.capacity = MAX_POINTS;

    /* No way. */
    api->grid_set_blocked(grid, WALL_X, GRID_SIZE - 1, true);
    CHECK(api->grid_build_regions(grid) == PLIB_OK);
    CHECK(api->find_path(grid, from, to, &path) == PLIB_ERROR_NOT_FOUND);
    CHECK(path.count == 0 && !path.is_complete);
    api->grid_destroy(grid);

    /* Search limit: closer, but not there. */
    config.max_expansions = 4;
    CHECK(api->grid_create(plib_core_get_api(), &config, &grid) == PLIB_OK);

    for (int z = 0; z < GRID_SIZE - 1; ++z)
    {
        api->grid_set_blocked(grid, WALL_X, z, true);
    }

    CHECK(api->grid_build_regions(grid) == PLIB_OK);
    CHECK(api->find_path(grid, from, to, &path) == PLIB_OK);
    CHECK(path.count > 0 && !path.is_complete);
    CHECK(api->get_last_expansions(grid) == 4);
    api->grid_destroy(grid);
}

/** @brief Positions no grid can hold are refused, quickly and without undefined behavior. */
static void test_v2_wild_positions(const plib_navigation_api_v2_t *const api)
{
    printf("v2 wild positions\n");

    static const float wild[] = { 1.0e6f, -1.0e6f, 1.0e30f, -1.0e30f, INFINITY, -INFINITY, NAN };
    const plib_navigation_grid_config_t config = make_grid_config(4, 4);
    const plib_vec3_t inside = { 1.5f, 0.0f, 1.5f };
    plib_navigation_grid_t *grid = NULL;
    plib_vec3_t point;
    plib_navigation_path_t path = { .points = &point, .capacity = 1 };
    bool is_refused = true;

    CHECK(api->grid_create(plib_core_get_api(), &config, &grid) == PLIB_OK);
    CHECK(api->grid_build_regions(grid) == PLIB_OK);

    for (int index = 0; index < (int)(sizeof(wild) / sizeof(wild[0])); ++index)
    {
        const plib_vec3_t outside = { wild[index], 0.0f, wild[index] };

        is_refused = is_refused && !api->is_walkable(grid, wild[index], 1.0f);
        is_refused = is_refused && !api->is_line_walkable(grid, inside, outside) && !api->is_line_walkable(grid, outside, inside);
        is_refused = is_refused && api->find_path(grid, inside, outside, &path) == PLIB_ERROR_NOT_FOUND;
        is_refused = is_refused && api->find_path(grid, outside, inside, &path) == PLIB_ERROR_NOT_FOUND;
        is_refused = is_refused && api->find_nearest_walkable(grid, outside, 2.0f, &point) == PLIB_ERROR_NOT_FOUND;
        is_refused = is_refused && api->find_nearest_walkable(grid, outside, NAN, &point) == PLIB_ERROR_NOT_FOUND;
    }

    CHECK(is_refused);

    /* A big enough radius reaches the grid from far away, at once. */
    const plib_vec3_t far_away = { 1.0e6f, 3.0f, 2.5f };

    CHECK(api->find_nearest_walkable(grid, far_away, 1.0e9f, &point) == PLIB_OK);
    CHECK(point.x == 3.5f && point.y == 3.0f && point.z == 2.5f);
    api->grid_destroy(grid);
}

/** @brief The cost of a path, measured in small steps. */
static float measure_path(const plib_navigation_api_v2_t *const api, const plib_navigation_grid_t *const grid, plib_vec3_t from, const plib_navigation_path_t *const path)
{
    float total = 0.0f;

    for (int32_t index = 0; index < path->count; ++index)
    {
        const plib_vec3_t to = path->points[index];
        const float length = hypotf(to.x - from.x, to.z - from.z);

        for (int step = 0; step < 100; ++step)
        {
            const float fraction = ((float)step + 0.5f) / 100.0f;

            total += length / 100.0f * api->get_cost(grid, from.x + (to.x - from.x) * fraction, from.z + (to.z - from.z) * fraction);
        }

        from = to;
    }

    return total;
}

/** @brief Paths go around mud when that is cheaper, and through it when it isn't. */
static void test_v2_costs(const plib_navigation_api_v2_t *const api)
{
    printf("v2 costs\n");

    const plib_navigation_grid_config_t config = make_grid_config(20, 11);
    const plib_vec3_t from = { 0.5f, 0.0f, 5.5f };
    const plib_vec3_t to = { 19.5f, 0.0f, 5.5f };
    plib_vec3_t points[64];
    plib_navigation_path_t path = { .points = points, .capacity = 64 };
    plib_navigation_grid_t *grid = NULL;
    bool is_dry = true;

    CHECK(api->grid_create(plib_core_get_api(), &config, &grid) == PLIB_OK);
    api->grid_build_regions(grid);
    CHECK(api->get_cost(grid, 0.5f, 0.5f) == 1.0f && api->get_cost(grid, -1.0f, 0.5f) == 0.0f && api->get_cost(NULL, 0.0f, 0.0f) == 0.0f);

    /* Mud across the middle, with a dry way along the top. */
    for (int32_t z = 1; z < 11; ++z)
    {
        for (int32_t x = 8; x < 12; ++x)
        {
            CHECK(api->grid_set_cost(grid, x, z, 5.0f) == PLIB_OK);
        }
    }

    CHECK(api->is_line_walkable(grid, from, to));
    CHECK(api->find_path(grid, from, to, &path) == PLIB_OK && path.is_complete && path.count >= 3 && path.count <= 8);
    CHECK(points[path.count - 1].x == to.x && points[path.count - 1].z == to.z);
    CHECK(measure_path(api, grid, from, &path) < 23.5f);

    /* A little mud isn't worth the way around: straight through. */
    for (int32_t z = 1; z < 11; ++z)
    {
        for (int32_t x = 8; x < 12; ++x)
        {
            api->grid_set_cost(grid, x, z, 1.2f);
        }
    }

    CHECK(api->find_path(grid, from, to, &path) == PLIB_OK && path.is_complete);
    CHECK(measure_path(api, grid, from, &path) < 20.0f);

    /* Everything costs the same: as if it cost nothing, but found by a search. */
    for (int32_t z = 0; z < 11; ++z)
    {
        for (int32_t x = 0; x < 20; ++x)
        {
            api->grid_set_cost(grid, x, z, 3.0f);
        }
    }

    const plib_vec3_t corner = { 19.3f, 0.0f, 9.8f };

    CHECK(api->find_path(grid, from, corner, &path) == PLIB_OK && path.is_complete);
    CHECK(measure_path(api, grid, from, &path) < hypotf(18.8f, 4.3f) * 3.0f * 1.03f);

    /* Inside one costly cell. */
    const plib_vec3_t near_from = { 0.9f, 0.0f, 5.1f };

    CHECK(api->find_path(grid, from, near_from, &path) == PLIB_OK && path.count == 1 && points[0].x == near_from.x);

    /* Back to 1: the straight line again, without a search. */
    for (int32_t z = 0; z < 11; ++z)
    {
        for (int32_t x = 0; x < 20; ++x)
        {
            api->grid_set_cost(grid, x, z, 1.0f);
        }
    }

    CHECK(api->find_path(grid, from, to, &path) == PLIB_OK && path.count == 1);

    /* Random costs: never worse than the straight line, and never through a wall. */
    uint64_t stream = 7;

    for (int32_t z = 0; z < 11; ++z)
    {
        for (int32_t x = 0; x < 20; ++x)
        {
            const uint32_t roll = plib_core_get_api()->random_u32(&stream) % 10;

            api->grid_set_blocked(grid, x, z, roll == 0 && z != 5);
            api->grid_set_cost(grid, x, z, 1.0f + (float)roll);
        }
    }

    api->grid_build_regions(grid);
    points[63] = to;

    const plib_navigation_path_t straight = { .points = &points[63], .count = 1 };
    const float straight_cost = measure_path(api, grid, from, &straight);

    CHECK(api->find_path(grid, from, to, &path) == PLIB_OK && path.is_complete);
    CHECK(measure_path(api, grid, from, &path) <= straight_cost * 1.02f);

    for (int32_t index = 0; index < path.count; ++index)
    {
        is_dry = is_dry && api->is_line_walkable(grid, (index > 0) ? points[index - 1] : from, points[index]);
    }

    CHECK(is_dry);
    CHECK(api->grid_set_cost(grid, 0, 0, 0.5f) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->grid_set_cost(grid, 0, 0, NAN) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->grid_set_cost(grid, 0, 0, 1001.0f) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->grid_set_cost(grid, 20, 0, 2.0f) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->grid_set_cost(NULL, 0, 0, 2.0f) == PLIB_ERROR_INVALID_ARGUMENT);
    api->grid_destroy(grid);
}

int main(void)
{
    const plib_plugin_desc_t *const desc = plib_navigation_plugin_descriptor();

    test_path_after_rebuild((const plib_navigation_api_t *)desc->api);
    test_long_path((const plib_navigation_api_t *)desc->api);

    const plib_navigation_api_v2_t *const api = plib_navigation_get_api_v2();

    CHECK(plib_core_publish_api(PLIB_NAVIGATION_API_NAME, PLIB_NAVIGATION_API_MAJOR, PLIB_NAVIGATION_API_MINOR, api) == PLIB_OK);
    CHECK(plib_core_get_api()->find_api(PLIB_NAVIGATION_API_NAME, 2, 0) == api);

    test_v2_out_of_memory(api);
    test_v2_bad_arguments(api);
    test_v2_path_results(api);
    test_v2_wild_positions(api);
    test_v2_costs(api);
    CHECK(plib_core_shutdown() == 0);

    printf("%d checks, %d failed\n", checks_run, checks_failed);
    return checks_failed == 0 ? 0 : 1;
}
