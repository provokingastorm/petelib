/**
 * @file petelib_navigation.c
 * @brief Grid navigation (see petelib_navigation.h).
 *
 * No raylib and no direct malloc: memory comes from the core.
 */

#define PETELIB_NO_DEPRECATED
#include "petelib_navigation.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define NAVIGATION_MODULE_NAME "navigation"
#define NAVIGATION_SQRT2 1.41421356f
#define NAVIGATION_DIRECTIONS 8
#define NAVIGATION_MAX_COORDINATE 1.0e9f /**< keeps float to int32_t conversions defined */
#define NAVIGATION_LINE_STEP 0.4f        /**< of a cell */
#define NAVIGATION_COST_STEP 0.25f       /**< of a cell, when costs are added up along a line */
#define NAVIGATION_START_RINGS 3         /**< how far a blocked start is moved, in cells */
#define NAVIGATION_GOAL_RINGS 5

typedef struct heap_entry_s
{
    float total_cost;
    int32_t cell;
} heap_entry_t;

struct plib_navigation_grid_s
{
    const plib_core_api_t *core;
    int32_t width, height, cell_count, max_expansions, heap_capacity;
    float cell_size, origin_x, origin_z;
    unsigned char *blocked;
    float *cost;         /**< of crossing a cell; 1 or more */
    int32_t costly_count; /**< cells above 1 */
    int32_t *region;
    float *path_cost;
    int32_t *parent;
    uint32_t *seen, *closed; /**< equal to `stamp`: marked by the current search */
    heap_entry_t *heap;
    uint32_t stamp;
    int32_t heap_count, region_count, last_expansions;
};

/* ========================================================================== */
/* Cells                                                                      */
/* ========================================================================== */

static bool in_grid(const plib_navigation_grid_t *const nav, const int32_t x, const int32_t z)
{
    return nav != NULL && x >= 0 && x < nav->width && z >= 0 && z < nav->height;
}

static int32_t get_coordinate(const float position, const float origin, const float cell_size)
{
    const float coordinate = floorf((position - origin) / cell_size);

    /* Written so that NaN lands outside the grid too. */
    if (!(coordinate > -NAVIGATION_MAX_COORDINATE))
    {
        return -(int32_t)NAVIGATION_MAX_COORDINATE;
    }

    return (coordinate < NAVIGATION_MAX_COORDINATE) ? (int32_t)coordinate : (int32_t)NAVIGATION_MAX_COORDINATE;
}

static int32_t coord_x(const plib_navigation_grid_t *const nav, const float x)
{
    return get_coordinate(x, nav->origin_x, nav->cell_size);
}

static int32_t coord_z(const plib_navigation_grid_t *const nav, const float z)
{
    return get_coordinate(z, nav->origin_z, nav->cell_size);
}

static bool open_cell(const plib_navigation_grid_t *const nav, const int32_t x, const int32_t z)
{
    return in_grid(nav, x, z) && nav->blocked[z * nav->width + x] == 0;
}

static plib_vec3_t center(const plib_navigation_grid_t *const nav, const int32_t cell, const float y)
{
    const int32_t x = cell % nav->width;
    const int32_t z = cell / nav->width;

    return (plib_vec3_t){ nav->origin_x + ((float)x + 0.5f) * nav->cell_size, y, nav->origin_z + ((float)z + 0.5f) * nav->cell_size };
}

/* ========================================================================== */
/* Grids                                                                      */
/* ========================================================================== */

/** @brief Allocates a cleared array, or returns NULL. */
static void *allocate_array(const plib_core_api_t *const core, const int32_t count, const size_t item_size)
{
    if ((size_t)count > SIZE_MAX / item_size)
    {
        return NULL;
    }

    void *const memory = core->allocate((size_t)count * item_size, 0, NAVIGATION_MODULE_NAME);

    if (memory != NULL)
    {
        memset(memory, 0, (size_t)count * item_size);
    }

    return memory;
}

static void grid_destroy(plib_navigation_grid_t *const nav)
{
    if (nav == NULL)
    {
        return;
    }

    const plib_core_api_t *const core = nav->core;

    core->release(nav->blocked);
    core->release(nav->cost);
    core->release(nav->region);
    core->release(nav->path_cost);
    core->release(nav->parent);
    core->release(nav->seen);
    core->release(nav->closed);
    core->release(nav->heap);
    core->release(nav);
}

static plib_result_t fail(const plib_core_api_t *const core, const plib_result_t result, const char *const message)
{
    core->log(PLIB_LOG_ERROR, NAVIGATION_MODULE_NAME, message);
    return result;
}

static plib_result_t grid_create(const plib_core_api_t *const core, const plib_navigation_grid_config_t *const config, plib_navigation_grid_t **const out_grid)
{
    if (out_grid != NULL)
    {
        *out_grid = NULL;
    }

    if (core == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT; /* nowhere to log */
    }

    if (config == NULL || out_grid == NULL)
    {
        return fail(core, PLIB_ERROR_INVALID_ARGUMENT, "grid_create: an argument is NULL");
    }

    if (config->struct_size < sizeof(*config))
    {
        return fail(core, PLIB_ERROR_INVALID_ARGUMENT, "grid_create: struct_size is not set");
    }

    /* Written so that NaN fails too. */
    if (config->width <= 0 || config->height <= 0 || !(config->cell_size > 0.0f) || config->max_expansions < 0)
    {
        return fail(core, PLIB_ERROR_INVALID_ARGUMENT, "grid_create: width, height and cell_size must be above 0");
    }

    if (config->width > INT32_MAX / config->height)
    {
        return fail(core, PLIB_ERROR_CAPACITY, "grid_create: too many cells");
    }

    /* A search visits every cell once at most, and adds up to 8 neighbors each time. */
    const int32_t cell_count = config->width * config->height;
    const bool has_limit = config->max_expansions > 0 && config->max_expansions < cell_count;
    const int32_t max_expansions = has_limit ? config->max_expansions : cell_count;

    if (max_expansions > INT32_MAX / NAVIGATION_DIRECTIONS)
    {
        return fail(core, PLIB_ERROR_CAPACITY, "grid_create: max_expansions is too high");
    }

    plib_navigation_grid_t *const nav = (plib_navigation_grid_t *)allocate_array(core, 1, sizeof(*nav));

    if (nav == NULL)
    {
        return fail(core, PLIB_ERROR_OUT_OF_MEMORY, "grid_create: out of memory");
    }

    nav->core = core;
    nav->width = config->width;
    nav->height = config->height;
    nav->cell_count = cell_count;
    nav->max_expansions = max_expansions;
    nav->heap_capacity = max_expansions * NAVIGATION_DIRECTIONS;
    nav->cell_size = config->cell_size;
    nav->origin_x = config->origin_x;
    nav->origin_z = config->origin_z;
    nav->blocked = (unsigned char *)allocate_array(core, cell_count, sizeof(*nav->blocked));
    nav->cost = (float *)allocate_array(core, cell_count, sizeof(*nav->cost));
    nav->region = (int32_t *)allocate_array(core, cell_count, sizeof(*nav->region));
    nav->path_cost = (float *)allocate_array(core, cell_count, sizeof(*nav->path_cost));
    nav->parent = (int32_t *)allocate_array(core, cell_count, sizeof(*nav->parent));
    nav->seen = (uint32_t *)allocate_array(core, cell_count, sizeof(*nav->seen));
    nav->closed = (uint32_t *)allocate_array(core, cell_count, sizeof(*nav->closed));
    nav->heap = (heap_entry_t *)allocate_array(core, nav->heap_capacity, sizeof(*nav->heap));

    if (nav->blocked == NULL || nav->cost == NULL || nav->region == NULL || nav->path_cost == NULL || nav->parent == NULL || nav->seen == NULL || nav->closed == NULL || nav->heap == NULL)
    {
        grid_destroy(nav);
        return fail(core, PLIB_ERROR_OUT_OF_MEMORY, "grid_create: out of memory");
    }

    for (int32_t cell = 0; cell < cell_count; ++cell)
    {
        nav->cost[cell] = 1.0f;
    }

    *out_grid = nav;
    return PLIB_OK;
}

static plib_result_t grid_set_blocked(plib_navigation_grid_t *const nav, const int32_t x, const int32_t z, const bool is_blocked)
{
    if (!in_grid(nav, x, z))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    nav->blocked[z * nav->width + x] = is_blocked ? 1 : 0;
    return PLIB_OK;
}

static plib_result_t grid_set_cost(plib_navigation_grid_t *const nav, const int32_t x, const int32_t z, const float cost)
{
    /* Below 1 the search would no longer find the cheapest path.  Written so that NaN fails too. */
    if (!in_grid(nav, x, z) || !(cost >= 1.0f && cost <= PLIB_NAVIGATION_MAX_COST))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    float *const cell_cost = &nav->cost[z * nav->width + x];

    nav->costly_count += (cost > 1.0f) - (*cell_cost > 1.0f);
    *cell_cost = cost;
    return PLIB_OK;
}

static float get_cost(const plib_navigation_grid_t *const nav, const float x, const float z)
{
    if (nav == NULL)
    {
        return 0.0f;
    }

    const int32_t cell_x = coord_x(nav, x);
    const int32_t cell_z = coord_z(nav, z);

    return in_grid(nav, cell_x, cell_z) ? nav->cost[cell_z * nav->width + cell_x] : 0.0f;
}

static plib_result_t grid_build_regions(plib_navigation_grid_t *const nav)
{
    if (nav == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    memset(nav->region, 0, (size_t)nav->cell_count * sizeof(*nav->region));

    int32_t *queue = nav->parent;
    int32_t label = 0;

    for (int32_t start = 0; start < nav->cell_count; ++start)
    {
        if (nav->blocked[start] || nav->region[start])
            continue;

        ++label;
        int32_t head = 0, tail = 0;
        queue[tail++] = start;
        nav->region[start] = label;

        while (head < tail)
        {
            int32_t cell = queue[head++], x = cell % nav->width, z = cell / nav->width;
            const int32_t neighbor_x[4] = { x + 1, x - 1, x, x }, neighbor_z[4] = { z, z, z + 1, z - 1 };

            for (int32_t direction = 0; direction < 4; ++direction)
                if (open_cell(nav, neighbor_x[direction], neighbor_z[direction]))
                {
                    int32_t next = neighbor_z[direction] * nav->width + neighbor_x[direction];

                    if (!nav->region[next] && tail < nav->cell_count)
                    {
                        nav->region[next] = label;
                        queue[tail++] = next;
                    }
                }
        }
    }

    nav->region_count = label;
    return PLIB_OK;
}

static bool is_walkable(const plib_navigation_grid_t *const nav, const float x, const float z)
{
    return nav != NULL && open_cell(nav, coord_x(nav, x), coord_z(nav, z));
}

static int32_t get_region(const plib_navigation_grid_t *const nav, const float x, const float z)
{
    if (nav == NULL)
    {
        return 0;
    }

    const int32_t cell_x = coord_x(nav, x);
    const int32_t cell_z = coord_z(nav, z);

    return in_grid(nav, cell_x, cell_z) ? nav->region[cell_z * nav->width + cell_x] : 0;
}

static int32_t get_region_count(const plib_navigation_grid_t *const nav)
{
    return (nav != NULL) ? nav->region_count : 0;
}

/* ========================================================================== */
/* Searches                                                                   */
/* ========================================================================== */

static int32_t get_lower(const int32_t left, const int32_t right)
{
    return (left < right) ? left : right;
}

static int32_t get_higher(const int32_t left, const int32_t right)
{
    return (left > right) ? left : right;
}

/**
 * @brief The open cell nearest to a position, looking `max_ring` cells away at most.
 *
 * Works outwards in square rings, visiting only the part of each that is
 * inside the grid, so a position far away costs no more than one close by.
 * @return The cell, or -1.
 */
static int32_t nearest_cell(const plib_navigation_grid_t *const nav, const float x, const float z, const int32_t max_ring)
{
    const int32_t cell_x = coord_x(nav, x);
    const int32_t cell_z = coord_z(nav, z);

    if (open_cell(nav, cell_x, cell_z))
    {
        return cell_z * nav->width + cell_x;
    }

    /* Offsets from the cell to the grid's edges. */
    const int32_t left = -cell_x;
    const int32_t right = nav->width - 1 - cell_x;
    const int32_t top = -cell_z;
    const int32_t bottom = nav->height - 1 - cell_z;
    const int32_t outside_x = get_higher(left, -right);
    const int32_t outside_z = get_higher(top, -bottom);
    const int32_t first_ring = get_higher(1, get_higher(outside_x, outside_z));
    const int32_t farthest = get_higher(get_higher(-left, right), get_higher(-top, bottom));
    const int32_t last_ring = get_lower(max_ring, farthest);

    for (int32_t ring = first_ring; ring <= last_ring; ++ring)
    {
        int32_t best_cell = -1;
        int64_t best_distance_squared = 0;

        for (int32_t offset_z = get_higher(-ring, top); offset_z <= get_lower(ring, bottom); ++offset_z)
        {
            for (int32_t offset_x = get_higher(-ring, left); offset_x <= get_lower(ring, right); ++offset_x)
            {
                if (abs(offset_x) != ring && abs(offset_z) != ring)
                {
                    continue;
                }

                if (!open_cell(nav, cell_x + offset_x, cell_z + offset_z))
                {
                    continue;
                }

                const int64_t distance_squared = (int64_t)offset_x * offset_x + (int64_t)offset_z * offset_z;

                if (best_cell < 0 || distance_squared < best_distance_squared)
                {
                    best_distance_squared = distance_squared;
                    best_cell = (cell_z + offset_z) * nav->width + cell_x + offset_x;
                }
            }
        }

        if (best_cell >= 0)
        {
            return best_cell;
        }
    }

    return -1;
}

static plib_result_t find_nearest_walkable(const plib_navigation_grid_t *const nav, const plib_vec3_t point, const float max_radius, plib_vec3_t *const out_point)
{
    if (out_point != NULL)
    {
        *out_point = point;
    }

    if (nav == NULL || out_point == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (is_walkable(nav, point.x, point.z))
    {
        return PLIB_OK;
    }

    /* The same limits as positions, and for the same reason. */
    const int32_t max_ring = get_coordinate(max_radius, 0.0f, nav->cell_size) + 1;
    const int32_t cell = nearest_cell(nav, point.x, point.z, max_ring);

    if (cell < 0)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    *out_point = center(nav, cell, point.y);
    return PLIB_OK;
}

static bool is_line_walkable(const plib_navigation_grid_t *const nav, const plib_vec3_t from, const plib_vec3_t to)
{
    if (nav == NULL)
    {
        return false;
    }

    const float delta_x = to.x - from.x;
    const float delta_z = to.z - from.z;
    const float length = sqrtf(delta_x * delta_x + delta_z * delta_z);
    const float longest = ((float)nav->width + (float)nav->height + 2.0f) * nav->cell_size;

    /* A longer line leaves the grid.  Written so that NaN fails too. */
    if (!(length <= longest))
    {
        return false;
    }

    const int32_t steps = (int32_t)(length / (nav->cell_size * NAVIGATION_LINE_STEP)) + 1;

    for (int32_t step = 0; step <= steps; ++step)
    {
        const float fraction = (float)step / (float)steps;

        if (!is_walkable(nav, from.x + delta_x * fraction, from.z + delta_z * fraction))
        {
            return false;
        }
    }

    return true;
}

static float get_distance(const plib_vec3_t from, const plib_vec3_t to)
{
    const float delta_x = to.x - from.x;
    const float delta_z = to.z - from.z;

    return sqrtf(delta_x * delta_x + delta_z * delta_z);
}

/**
 * @brief Can a walkable straight line replace a way that costs `limit`?
 *
 * Costs are in cells, as in `path_cost`.  Without costly cells a straight line always can.
 */
static bool is_line_cheap(const plib_navigation_grid_t *const nav, const plib_vec3_t from, const plib_vec3_t to, const float limit)
{
    if (!is_line_walkable(nav, from, to))
    {
        return false;
    }

    if (nav->costly_count == 0)
    {
        return true;
    }

    const float length = get_distance(from, to) / nav->cell_size;
    const int32_t steps = (int32_t)(length / NAVIGATION_COST_STEP) + 1;
    float total = 0.0f;

    for (int32_t step = 0; step < steps; ++step)
    {
        const float fraction = ((float)step + 0.5f) / (float)steps;

        total += get_cost(nav, from.x + (to.x - from.x) * fraction, from.z + (to.z - from.z) * fraction);
    }

    return total * length / (float)steps <= limit * 1.001f + 0.001f;
}

static void heap_push(plib_navigation_grid_t *nav, float total_cost, int32_t cell)
{
    if (nav->heap_count >= nav->heap_capacity)
        return;

    int32_t slot = nav->heap_count++;

    while (slot > 0)
    {
        int32_t parent = (slot - 1) / 2;

        if (nav->heap[parent].total_cost <= total_cost)
            break;

        nav->heap[slot] = nav->heap[parent];
        slot = parent;
    }

    nav->heap[slot] = (heap_entry_t){ total_cost, cell };
}

static int32_t heap_pop(plib_navigation_grid_t *nav)
{
    if (nav->heap_count <= 0)
        return -1;

    int32_t top_cell = nav->heap[0].cell;
    heap_entry_t last = nav->heap[--nav->heap_count];
    int32_t slot = 0;

    for (;;)
    {
        int32_t left = slot * 2 + 1;

        if (left >= nav->heap_count)
            break;

        int32_t child = left;

        if (left + 1 < nav->heap_count && nav->heap[left + 1].total_cost < nav->heap[left].total_cost)
            child = left + 1;

        if (nav->heap[child].total_cost >= last.total_cost)
            break;

        nav->heap[slot] = nav->heap[child];
        slot = child;
    }

    if (nav->heap_count > 0)
        nav->heap[slot] = last;

    return top_cell;
}

static float heuristic(const plib_navigation_grid_t *nav, int32_t from_cell, int32_t to_cell)
{
    int32_t distance_x = abs(from_cell % nav->width - to_cell % nav->width);
    int32_t distance_z = abs(from_cell / nav->width - to_cell / nav->width);
    int32_t shorter = distance_x < distance_z ? distance_x : distance_z;
    int32_t longer = distance_x < distance_z ? distance_z : distance_x;
    return (float)longer + (NAVIGATION_SQRT2 - 1.0f) * (float)shorter;
}

static plib_result_t find_path(plib_navigation_grid_t *const nav, const plib_vec3_t from, const plib_vec3_t to, plib_navigation_path_t *const out_path)
{
    if (out_path != NULL)
    {
        out_path->count = 0;
        out_path->is_complete = false;
    }

    if (nav == NULL || out_path == NULL || out_path->points == NULL || out_path->capacity <= 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const int32_t start = nearest_cell(nav, from.x, from.z, NAVIGATION_START_RINGS);
    const int32_t goal = nearest_cell(nav, to.x, to.z, NAVIGATION_GOAL_RINGS);

    if (start < 0 || goal < 0 || nav->region[start] != nav->region[goal])
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    /* Nothing is cheaper than a straight line at the lowest cost. */
    if (is_line_cheap(nav, from, to, (start == goal) ? INFINITY : get_distance(from, to) / nav->cell_size))
    {
        out_path->points[0] = to;
        out_path->count = 1;
        out_path->is_complete = true;
        return PLIB_OK;
    }

    if (++nav->stamp == 0)
    {
        memset(nav->seen, 0, (size_t)nav->cell_count * sizeof(*nav->seen));
        memset(nav->closed, 0, (size_t)nav->cell_count * sizeof(*nav->closed));

        nav->stamp = 1;
    }

    uint32_t stamp = nav->stamp;
    nav->heap_count = 0;
    nav->path_cost[start] = 0;
    nav->parent[start] = -1;
    nav->seen[start] = stamp;

    heap_push(nav, heuristic(nav, start, goal), start);

    int32_t best_cell = start;
    float best_estimate = heuristic(nav, start, goal);
    bool found = false;
    int32_t expansions = 0;
    static const int32_t offset_x[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, offset_z[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };

    while (expansions < nav->max_expansions)
    {
        int32_t cell = heap_pop(nav);

        if (cell < 0)
            break;

        if (nav->closed[cell] == stamp)
            continue;

        nav->closed[cell] = stamp;
        ++expansions;

        if (cell == goal)
        {
            found = true;
            break;
        }

        float estimate = heuristic(nav, cell, goal);

        if (estimate < best_estimate)
        {
            best_estimate = estimate;
            best_cell = cell;
        }

        int32_t x = cell % nav->width, z = cell / nav->width;

        for (int32_t direction = 0; direction < 8; ++direction)
        {
            int32_t neighbor_x = x + offset_x[direction], neighbor_z = z + offset_z[direction];

            if (!open_cell(nav, neighbor_x, neighbor_z))
                continue;

            if (direction >= 4 && (!open_cell(nav, neighbor_x, z) || !open_cell(nav, x, neighbor_z)))
                continue;

            int32_t next = neighbor_z * nav->width + neighbor_x;

            if (nav->closed[next] == stamp)
                continue;

            /* Half of the step is in each cell. */
            float step_cost = (nav->cost[cell] + nav->cost[next]) * 0.5f;
            float cost = nav->path_cost[cell] + (direction >= 4 ? NAVIGATION_SQRT2 : 1.0f) * step_cost;

            if (nav->seen[next] != stamp || cost < nav->path_cost[next])
            {
                nav->seen[next] = stamp;
                nav->path_cost[next] = cost;
                nav->parent[next] = cell;

                heap_push(nav, cost + heuristic(nav, next, goal), next);
            }
        }
    }

    nav->last_expansions = expansions;
    int32_t end_cell = found ? goal : best_cell;

    if (end_cell == start)
        return PLIB_ERROR_NOT_FOUND;

    /* Turn the parent links around, so they lead from the start to the end (-1).  Reusing them
     * keeps the path length unlimited. */
    int32_t *next_cell = nav->parent;

    for (int32_t cell = end_cell, following = -1; cell >= 0;)
    {
        int32_t previous = nav->parent[cell];
        next_cell[cell] = following;
        following = cell;
        cell = previous;
    }

    int32_t count = 0, cell = next_cell[start];
    plib_vec3_t anchor = from;
    float anchor_cost = -get_distance(from, center(nav, start, from.y)) / nav->cell_size * nav->cost[start];

    while (cell >= 0 && count < out_path->capacity)
    {
        while (next_cell[cell] >= 0 && is_line_cheap(nav, anchor, center(nav, next_cell[cell], from.y), nav->path_cost[next_cell[cell]] - anchor_cost))
            cell = next_cell[cell];

        plib_vec3_t waypoint = center(nav, cell, from.y);

        if (cell == goal && found)
            waypoint = to;

        out_path->points[count++] = waypoint;
        anchor = waypoint;
        anchor_cost = nav->path_cost[cell];
        cell = next_cell[cell];
    }

    out_path->count = count;
    out_path->is_complete = found && cell < 0;
    return (cell >= 0) ? PLIB_ERROR_CAPACITY : PLIB_OK;
}

static int32_t get_last_expansions(const plib_navigation_grid_t *const nav)
{
    return (nav != NULL) ? nav->last_expansions : 0;
}

static const plib_navigation_api_v2_t navigation_api = {
    .struct_size = sizeof(plib_navigation_api_v2_t),
    .grid_create = grid_create,
    .grid_destroy = grid_destroy,
    .grid_set_blocked = grid_set_blocked,
    .grid_build_regions = grid_build_regions,
    .is_walkable = is_walkable,
    .get_region = get_region,
    .get_region_count = get_region_count,
    .find_nearest_walkable = find_nearest_walkable,
    .is_line_walkable = is_line_walkable,
    .find_path = find_path,
    .get_last_expansions = get_last_expansions,
    .grid_set_cost = grid_set_cost,
    .get_cost = get_cost,
};

const plib_navigation_api_v2_t *plib_navigation_get_api_v2(void)
{
    return &navigation_api;
}

static const plib_plugin_desc_v2_t navigation_desc = {
    .abi_version = PLIB_PLUGIN_ABI_VERSION_2,
    .struct_size = sizeof(plib_plugin_desc_v2_t),
    .name = PLIB_NAVIGATION_API_NAME,
    .api = &navigation_api,
    .api_size = sizeof(navigation_api),
    .api_major = PLIB_NAVIGATION_API_MAJOR,
    .api_minor = PLIB_NAVIGATION_API_MINOR,
    /* Covers the grids too: raise it when plib_navigation_grid_s changes. */
    .state_version = 2,
};

const plib_plugin_desc_v2_t *plib_navigation_get_plugin_desc_v2(void)
{
    return &navigation_desc;
}
