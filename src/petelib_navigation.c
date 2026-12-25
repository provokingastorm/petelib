#include "petelib_navigation.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PLIB_NAV_SQRT2 1.41421356f
#define PLIB_NAV_MAX_RAW_PATH 8192

typedef struct plib_nav_heap_entry_s
{
    float total_cost;
    int cell;
} plib_nav_heap_entry_t;
typedef struct plib_nav_impl_s
{
    int width, height, cell_count, max_expansions, heap_capacity;
    float cell_size, origin_x, origin_z;
    unsigned char *blocked;
    unsigned short *component;
    float *path_cost;
    int *parent;
    unsigned int *seen, *closed;
    plib_nav_heap_entry_t *heap;
    unsigned int stamp;
    int heap_count, component_count, last_expansions;
} plib_nav_impl_t;

static plib_nav_impl_t *get_impl(const plib_nav_grid_t *grid)
{
    return grid != NULL ? (plib_nav_impl_t *)grid->implementation : NULL;
}
static bool in_grid(const plib_nav_impl_t *nav, int x, int z)
{
    return nav != NULL && x >= 0 && x < nav->width && z >= 0 && z < nav->height;
}
static int coord_x(const plib_nav_impl_t *nav, float x)
{
    return (int)floorf((x - nav->origin_x) / nav->cell_size);
}
static int coord_z(const plib_nav_impl_t *nav, float z)
{
    return (int)floorf((z - nav->origin_z) / nav->cell_size);
}
static bool open_cell(const plib_nav_impl_t *nav, int x, int z)
{
    return in_grid(nav, x, z) && nav->blocked[z * nav->width + x] == 0;
}
static Vector3 center(const plib_nav_impl_t *nav, int cell, float y)
{
    int x = cell % nav->width, z = cell / nav->width;
    return (Vector3){ nav->origin_x + ((float)x + 0.5f) * nav->cell_size, y, nav->origin_z + ((float)z + 0.5f) * nav->cell_size };
}

static bool grid_init(plib_nav_grid_t *grid, int width, int height, float cell_size, float origin_x,
                      float origin_z, int max_expansions)
{
    if (!grid || width <= 0 || height <= 0 || cell_size <= 0.0f || max_expansions <= 0 ||
        max_expansions > INT32_MAX / 8 || width > INT32_MAX / height)
        return false;

    grid->implementation = NULL;
    plib_nav_impl_t *nav = (plib_nav_impl_t *)calloc(1, sizeof(*nav));

    if (!nav)
        return false;

    nav->width = width;
    nav->height = height;
    nav->cell_count = width * height;
    nav->max_expansions = max_expansions;
    nav->heap_capacity = max_expansions * 8;

    if (nav->heap_capacity < max_expansions)
    {
        free(nav);
        return false;
    }

    nav->cell_size = cell_size;
    nav->origin_x = origin_x;
    nav->origin_z = origin_z;
    nav->blocked = (unsigned char *)calloc((size_t)nav->cell_count, sizeof(*nav->blocked));
    nav->component = (unsigned short *)calloc((size_t)nav->cell_count, sizeof(*nav->component));
    nav->path_cost = (float *)malloc((size_t)nav->cell_count * sizeof(*nav->path_cost));
    nav->parent = (int *)malloc((size_t)nav->cell_count * sizeof(*nav->parent));
    nav->seen = (unsigned int *)calloc((size_t)nav->cell_count, sizeof(*nav->seen));
    nav->closed = (unsigned int *)calloc((size_t)nav->cell_count, sizeof(*nav->closed));
    nav->heap = (plib_nav_heap_entry_t *)malloc((size_t)nav->heap_capacity * sizeof(*nav->heap));

    if (!nav->blocked || !nav->component || !nav->path_cost || !nav->parent || !nav->seen || !nav->closed || !nav->heap)
    {
        free(nav->blocked);
        free(nav->component);
        free(nav->path_cost);
        free(nav->parent);
        free(nav->seen);
        free(nav->closed);
        free(nav->heap);
        free(nav);
        return false;
    }

    grid->implementation = nav;
    return true;
}
static void grid_shutdown(plib_nav_grid_t *grid)
{
    plib_nav_impl_t *nav = get_impl(grid);

    if (!nav)
        return;

    free(nav->blocked);
    free(nav->component);
    free(nav->path_cost);
    free(nav->parent);
    free(nav->seen);
    free(nav->closed);
    free(nav->heap);
    free(nav);

    grid->implementation = NULL;
}
static void set_blocked(plib_nav_grid_t *grid, int x, int z, bool blocked)
{
    plib_nav_impl_t *nav = get_impl(grid);

    if (in_grid(nav, x, z))
        nav->blocked[z * nav->width + x] = blocked ? 1 : 0;
}
static bool build_components(plib_nav_grid_t *grid)
{
    plib_nav_impl_t *nav = get_impl(grid);

    if (!nav)
        return false;

    memset(nav->component, 0, (size_t)nav->cell_count * sizeof(*nav->component));

    int *queue = nav->parent;
    unsigned short label = 0;

    for (int start = 0; start < nav->cell_count; ++start)
    {
        if (nav->blocked[start] || nav->component[start])
            continue;

        if (label == 65535u)
            break;

        ++label;
        int head = 0, tail = 0;
        queue[tail++] = start;
        nav->component[start] = label;

        while (head < tail)
        {
            int cell = queue[head++], x = cell % nav->width, z = cell / nav->width;
            const int neighbor_x[4] = { x + 1, x - 1, x, x }, neighbor_z[4] = { z, z, z + 1, z - 1 };

            for (int direction = 0; direction < 4; ++direction)
                if (open_cell(nav, neighbor_x[direction], neighbor_z[direction]))
                {
                    int next = neighbor_z[direction] * nav->width + neighbor_x[direction];

                    if (!nav->component[next] && tail < nav->cell_count)
                    {
                        nav->component[next] = label;
                        queue[tail++] = next;
                    }
                }
        }
    }

    nav->component_count = label;
    return true;
}
static bool walkable(const plib_nav_grid_t *grid, float x, float z)
{
    plib_nav_impl_t *nav = get_impl(grid);
    return nav && open_cell(nav, coord_x(nav, x), coord_z(nav, z));
}
static int component_at(const plib_nav_grid_t *grid, float x, float z)
{
    plib_nav_impl_t *nav = get_impl(grid);
    int cell_x, cell_z;

    if (!nav)
        return 0;

    cell_x = coord_x(nav, x);
    cell_z = coord_z(nav, z);
    return in_grid(nav, cell_x, cell_z) ? nav->component[cell_z * nav->width + cell_x] : 0;
}
static int component_count(const plib_nav_grid_t *grid)
{
    plib_nav_impl_t *nav = get_impl(grid);
    return nav ? nav->component_count : 0;
}
static int nearest_cell(const plib_nav_impl_t *nav, float x, float z, int max_ring)
{
    int cell_x = coord_x(nav, x), cell_z = coord_z(nav, z);

    if (open_cell(nav, cell_x, cell_z))
        return cell_z * nav->width + cell_x;

    for (int ring = 1; ring <= max_ring; ++ring)
    {
        int best_cell = -1;
        float best_distance_squared = 1.0e30f;

        for (int offset_z = -ring; offset_z <= ring; ++offset_z)
            for (int offset_x = -ring; offset_x <= ring; ++offset_x)
            {
                if (abs(offset_x) != ring && abs(offset_z) != ring)
                    continue;

                if (!open_cell(nav, cell_x + offset_x, cell_z + offset_z))
                    continue;

                float distance_squared = (float)(offset_x * offset_x + offset_z * offset_z);

                if (distance_squared < best_distance_squared)
                {
                    best_distance_squared = distance_squared;
                    best_cell = (cell_z + offset_z) * nav->width + cell_x + offset_x;
                }
            }

        if (best_cell >= 0)
            return best_cell;
    }

    return -1;
}
static Vector3 nearest_walkable(const plib_nav_grid_t *grid, Vector3 point, float max_radius)
{
    plib_nav_impl_t *nav = get_impl(grid);

    if (!nav)
        return point;

    int cell = nearest_cell(nav, point.x, point.z, (int)(max_radius / nav->cell_size) + 1);

    if (cell < 0 || (cell == coord_z(nav, point.z) * nav->width + coord_x(nav, point.x)))
        return point;

    return center(nav, cell, point.y);
}
static bool line_walkable(const plib_nav_grid_t *grid, Vector3 from, Vector3 to)
{
    plib_nav_impl_t *nav = get_impl(grid);

    if (!nav)
        return false;

    float delta_x = to.x - from.x, delta_z = to.z - from.z, length = sqrtf(delta_x * delta_x + delta_z * delta_z);
    int steps = (int)(length / (nav->cell_size * 0.4f)) + 1;

    for (int step = 0; step <= steps; ++step)
    {
        float fraction = (float)step / (float)steps;

        if (!walkable(grid, from.x + delta_x * fraction, from.z + delta_z * fraction))
            return false;
    }

    return true;
}
static void heap_push(plib_nav_impl_t *nav, float total_cost, int cell)
{
    if (nav->heap_count >= nav->heap_capacity)
        return;

    int slot = nav->heap_count++;

    while (slot > 0)
    {
        int parent = (slot - 1) / 2;

        if (nav->heap[parent].total_cost <= total_cost)
            break;

        nav->heap[slot] = nav->heap[parent];
        slot = parent;
    }

    nav->heap[slot] = (plib_nav_heap_entry_t){ total_cost, cell };
}
static int heap_pop(plib_nav_impl_t *nav)
{
    if (nav->heap_count <= 0)
        return -1;

    int top_cell = nav->heap[0].cell;
    plib_nav_heap_entry_t last = nav->heap[--nav->heap_count];
    int slot = 0;

    for (;;)
    {
        int left = slot * 2 + 1;

        if (left >= nav->heap_count)
            break;

        int child = left;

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
static float heuristic(const plib_nav_impl_t *nav, int from_cell, int to_cell)
{
    int distance_x = abs(from_cell % nav->width - to_cell % nav->width);
    int distance_z = abs(from_cell / nav->width - to_cell / nav->width);
    int shorter = distance_x < distance_z ? distance_x : distance_z;
    int longer = distance_x < distance_z ? distance_z : distance_x;
    return (float)longer + (PLIB_NAV_SQRT2 - 1.0f) * (float)shorter;
}
static int find_path(plib_nav_grid_t *grid, Vector3 from, Vector3 to, Vector3 *out, int max_points,
                     bool *complete)
{
    plib_nav_impl_t *nav = get_impl(grid);

    if (complete)
        *complete = false;

    if (!nav || !out || max_points <= 0)
        return 0;

    int start = nearest_cell(nav, from.x, from.z, 3), goal = nearest_cell(nav, to.x, to.z, 5);

    if (start < 0 || goal < 0 || nav->component[start] != nav->component[goal])
        return 0;

    if (line_walkable(grid, from, to))
    {
        out[0] = to;

        if (complete)
            *complete = true;

        return 1;
    }

    if (++nav->stamp == 0)
    {
        memset(nav->seen, 0, (size_t)nav->cell_count * sizeof(*nav->seen));
        memset(nav->closed, 0, (size_t)nav->cell_count * sizeof(*nav->closed));

        nav->stamp = 1;
    }

    unsigned int stamp = nav->stamp;
    nav->heap_count = 0;
    nav->path_cost[start] = 0;
    nav->parent[start] = -1;
    nav->seen[start] = stamp;

    heap_push(nav, heuristic(nav, start, goal), start);

    int best_cell = start;
    float best_estimate = heuristic(nav, start, goal);
    bool found = false;
    int expansions = 0;
    static const int offset_x[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, offset_z[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };

    while (expansions < nav->max_expansions)
    {
        int cell = heap_pop(nav);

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

        int x = cell % nav->width, z = cell / nav->width;

        for (int direction = 0; direction < 8; ++direction)
        {
            int neighbor_x = x + offset_x[direction], neighbor_z = z + offset_z[direction];

            if (!open_cell(nav, neighbor_x, neighbor_z))
                continue;

            if (direction >= 4 && (!open_cell(nav, neighbor_x, z) || !open_cell(nav, x, neighbor_z)))
                continue;

            int next = neighbor_z * nav->width + neighbor_x;

            if (nav->closed[next] == stamp)
                continue;

            float cost = nav->path_cost[cell] + (direction >= 4 ? PLIB_NAV_SQRT2 : 1.0f);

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
    int end_cell = found ? goal : best_cell;

    if (end_cell == start)
        return 0;

    int raw_path[PLIB_NAV_MAX_RAW_PATH], raw_count = 0;

    for (int cell = end_cell; cell >= 0 && raw_count < PLIB_NAV_MAX_RAW_PATH; cell = nav->parent[cell])
    {
        raw_path[raw_count++] = cell;

        if (cell == start)
            break;
    }

    if (raw_count == 0 || raw_path[raw_count - 1] != start)
        return 0;

    for (int front = 0, back = raw_count - 1; front < back; ++front, --back)
    {
        int swap = raw_path[front];
        raw_path[front] = raw_path[back];
        raw_path[back] = swap;
    }

    int count = 0, index = 1;
    Vector3 anchor = from;

    while (index < raw_count && count < max_points)
    {
        int reach = index;

        while (reach + 1 < raw_count &&
               line_walkable(grid, anchor, center(nav, raw_path[reach + 1], from.y)))
            ++reach;

        Vector3 waypoint = center(nav, raw_path[reach], from.y);

        if (reach == raw_count - 1 && found)
            waypoint = to;

        out[count++] = waypoint;
        anchor = waypoint;
        index = reach + 1;
    }

    if (complete)
        *complete = found && index >= raw_count;

    return count;
}
static int last_expansions(const plib_nav_grid_t *grid)
{
    plib_nav_impl_t *nav = get_impl(grid);
    return nav ? nav->last_expansions : 0;
}

static const plib_navigation_api_t navigation_api =
{
    grid_init,     grid_shutdown, set_blocked,     build_components,
    walkable,      component_at,  component_count, nearest_walkable,
    line_walkable, find_path,     last_expansions
};
static const plib_plugin_desc_t navigation_desc = { .abi_version = PLIB_PLUGIN_ABI_VERSION, .name = PLIB_NAVIGATION_PLUGIN_NAME, .version = PLIB_NAVIGATION_PLUGIN_VERSION, .api = &navigation_api };
const plib_plugin_desc_t *plib_navigation_plugin_descriptor(void)
{
    return &navigation_desc;
}
