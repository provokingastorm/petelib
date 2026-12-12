#include "petelib_navigation.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PLIB_NAV_SQRT2 1.41421356f
#define PLIB_NAV_MAX_RAW_PATH 8192

typedef struct plib_nav_heap_entry_s
{
    float f;
    int cell;
} plib_nav_heap_entry_t;
typedef struct plib_nav_impl_s
{
    int width, height, cell_count, max_expansions, heap_capacity;
    float cell_size, origin_x, origin_z;
    unsigned char *blocked;
    unsigned short *component;
    float *g;
    int *parent;
    unsigned int *seen, *closed;
    plib_nav_heap_entry_t *heap;
    unsigned int stamp;
    int heap_count, component_count, last_expansions;
} plib_nav_impl_t;

static plib_nav_impl_t *impl(const plib_nav_grid_t *grid)
{
    return grid != NULL ? (plib_nav_impl_t *)grid->implementation : NULL;
}
static bool in_grid(const plib_nav_impl_t *n, int x, int z)
{
    return n != NULL && x >= 0 && x < n->width && z >= 0 && z < n->height;
}
static int coord_x(const plib_nav_impl_t *n, float x)
{
    return (int)floorf((x - n->origin_x) / n->cell_size);
}
static int coord_z(const plib_nav_impl_t *n, float z)
{
    return (int)floorf((z - n->origin_z) / n->cell_size);
}
static bool open_cell(const plib_nav_impl_t *n, int x, int z)
{
    return in_grid(n, x, z) && n->blocked[z * n->width + x] == 0;
}
static Vector3 center(const plib_nav_impl_t *n, int cell, float y)
{
    int x = cell % n->width, z = cell / n->width;
    return (Vector3)
    {
        n->origin_x + ((float)x + 0.5f) * n->cell_size, y,
                      n->origin_z + ((float)z + 0.5f) * n->cell_size
                      }
                      ;
}

static bool grid_init(plib_nav_grid_t *grid, int width, int height, float cell_size, float origin_x,
                      float origin_z, int max_expansions)
{
    if (!grid || width <= 0 || height <= 0 || cell_size <= 0.0f || max_expansions <= 0 ||
        max_expansions > INT32_MAX / 8 || width > INT32_MAX / height)
        return false;
    grid->implementation = NULL;
    plib_nav_impl_t *n = (plib_nav_impl_t *)calloc(1, sizeof(*n));
    if (!n)
        return false;
    n->width = width;
    n->height = height;
    n->cell_count = width * height;
    n->max_expansions = max_expansions;
    n->heap_capacity = max_expansions * 8;
    if (n->heap_capacity < max_expansions)
    {
        free(n);
        return false;
    }
    n->cell_size = cell_size;
    n->origin_x = origin_x;
    n->origin_z = origin_z;
    n->blocked = (unsigned char *)calloc((size_t)n->cell_count, sizeof(*n->blocked));
    n->component = (unsigned short *)calloc((size_t)n->cell_count, sizeof(*n->component));
    n->g = (float *)malloc((size_t)n->cell_count * sizeof(*n->g));
    n->parent = (int *)malloc((size_t)n->cell_count * sizeof(*n->parent));
    n->seen = (unsigned int *)calloc((size_t)n->cell_count, sizeof(*n->seen));
    n->closed = (unsigned int *)calloc((size_t)n->cell_count, sizeof(*n->closed));
    n->heap = (plib_nav_heap_entry_t *)malloc((size_t)n->heap_capacity * sizeof(*n->heap));
    if (!n->blocked || !n->component || !n->g || !n->parent || !n->seen || !n->closed || !n->heap)
    {
        free(n->blocked);
        free(n->component);
        free(n->g);
        free(n->parent);
        free(n->seen);
        free(n->closed);
        free(n->heap);
        free(n);
        return false;
    }
    grid->implementation = n;
    return true;
}
static void grid_shutdown(plib_nav_grid_t *grid)
{
    plib_nav_impl_t *n = impl(grid);
    if (!n)
        return;
    free(n->blocked);
    free(n->component);
    free(n->g);
    free(n->parent);
    free(n->seen);
    free(n->closed);
    free(n->heap);
    free(n);
    grid->implementation = NULL;
}
static void set_blocked(plib_nav_grid_t *grid, int x, int z, bool blocked)
{
    plib_nav_impl_t *n = impl(grid);
    if (in_grid(n, x, z))
        n->blocked[z * n->width + x] = blocked ? 1 : 0;
}
static bool build_components(plib_nav_grid_t *grid)
{
    plib_nav_impl_t *n = impl(grid);
    if (!n)
        return false;
    memset(n->component, 0, (size_t)n->cell_count * sizeof(*n->component));
    int *queue = n->parent;
    unsigned short label = 0;
    for (int start = 0; start < n->cell_count; ++start)
    {
        if (n->blocked[start] || n->component[start])
            continue;
        if (label == 65535u)
            break;
        ++label;
        int head = 0, tail = 0;
        queue[tail++] = start;
        n->component[start] = label;
        while (head < tail)
        {
            int cell = queue[head++], x = cell % n->width, z = cell / n->width;
            const int nx[4] =
            {
                x + 1, x - 1, x, x
            }
            , nz[4] =
            {
                z, z, z + 1, z - 1
            }
            ;
            for (int d = 0; d < 4; ++d)
                if (open_cell(n, nx[d], nz[d]))
                {
                    int next = nz[d] * n->width + nx[d];
                    if (!n->component[next] && tail < n->cell_count)
                    {
                        n->component[next] = label;
                        queue[tail++] = next;
                    }
                }
        }
    }
    n->component_count = label;
    n->stamp = 0;
    return true;
}
static bool walkable(const plib_nav_grid_t *grid, float x, float z)
{
    plib_nav_impl_t *n = impl(grid);
    return n && open_cell(n, coord_x(n, x), coord_z(n, z));
}
static int component_at(const plib_nav_grid_t *grid, float x, float z)
{
    plib_nav_impl_t *n = impl(grid);
    int cx, cz;
    if (!n)
        return 0;
    cx = coord_x(n, x);
    cz = coord_z(n, z);
    return in_grid(n, cx, cz) ? n->component[cz * n->width + cx] : 0;
}
static int component_count(const plib_nav_grid_t *grid)
{
    plib_nav_impl_t *n = impl(grid);
    return n ? n->component_count : 0;
}
static int nearest_cell(const plib_nav_impl_t *n, float x, float z, int max_ring)
{
    int cx = coord_x(n, x), cz = coord_z(n, z);
    if (open_cell(n, cx, cz))
        return cz * n->width + cx;
    for (int ring = 1; ring <= max_ring; ++ring)
    {
        int best = -1;
        float best_d = 1.0e30f;
        for (int dz = -ring; dz <= ring; ++dz)
            for (int dx = -ring; dx <= ring; ++dx)
            {
                if (abs(dx) != ring && abs(dz) != ring)
                    continue;
                if (!open_cell(n, cx + dx, cz + dz))
                    continue;
                float d = (float)(dx * dx + dz * dz);
                if (d < best_d)
                {
                    best_d = d;
                    best = (cz + dz) * n->width + cx + dx;
                }
            }
        if (best >= 0)
            return best;
    }
    return -1;
}
static Vector3 nearest_walkable(const plib_nav_grid_t *grid, Vector3 point, float max_radius)
{
    plib_nav_impl_t *n = impl(grid);
    if (!n)
        return point;
    int cell = nearest_cell(n, point.x, point.z, (int)(max_radius / n->cell_size) + 1);
    if (cell < 0 || (cell == coord_z(n, point.z) * n->width + coord_x(n, point.x)))
        return point;
    return center(n, cell, point.y);
}
static bool line_walkable(const plib_nav_grid_t *grid, Vector3 from, Vector3 to)
{
    plib_nav_impl_t *n = impl(grid);
    if (!n)
        return false;
    float dx = to.x - from.x, dz = to.z - from.z, length = sqrtf(dx * dx + dz * dz);
    int steps = (int)(length / (n->cell_size * 0.4f)) + 1;
    for (int i = 0; i <= steps; ++i)
    {
        float t = (float)i / (float)steps;
        if (!walkable(grid, from.x + dx * t, from.z + dz * t))
            return false;
    }
    return true;
}
static void heap_push(plib_nav_impl_t *n, float f, int cell)
{
    if (n->heap_count >= n->heap_capacity)
        return;
    int i = n->heap_count++;
    while (i > 0)
    {
        int p = (i - 1) / 2;
        if (n->heap[p].f <= f)
            break;
        n->heap[i] = n->heap[p];
        i = p;
    }
    n->heap[i] = (plib_nav_heap_entry_t)
    {
        f, cell
    }
    ;
}
static int heap_pop(plib_nav_impl_t *n)
{
    if (n->heap_count <= 0)
        return -1;
    int top = n->heap[0].cell;
    plib_nav_heap_entry_t last = n->heap[--n->heap_count];
    int i = 0;
    for (;;)
    {
        int left = i * 2 + 1;
        if (left >= n->heap_count)
            break;
        int child = left;
        if (left + 1 < n->heap_count && n->heap[left + 1].f < n->heap[left].f)
            child = left + 1;
        if (n->heap[child].f >= last.f)
            break;
        n->heap[i] = n->heap[child];
        i = child;
    }
    if (n->heap_count > 0)
        n->heap[i] = last;
    return top;
}
static float heuristic(const plib_nav_impl_t *n, int a, int b)
{
    int dx = abs(a % n->width - b % n->width), dz = abs(a / n->width - b / n->width),
        lo = dx < dz ? dx : dz, hi = dx < dz ? dz : dx;
    return (float)hi + (PLIB_NAV_SQRT2 - 1.0f) * (float)lo;
}
static int find_path(plib_nav_grid_t *grid, Vector3 from, Vector3 to, Vector3 *out, int max_points,
                     bool *complete)
{
    plib_nav_impl_t *n = impl(grid);
    if (complete)
        *complete = false;
    if (!n || !out || max_points <= 0)
        return 0;
    int start = nearest_cell(n, from.x, from.z, 3), goal = nearest_cell(n, to.x, to.z, 5);
    if (start < 0 || goal < 0 || n->component[start] != n->component[goal])
        return 0;
    if (line_walkable(grid, from, to))
    {
        out[0] = to;
        if (complete)
            *complete = true;
        return 1;
    }
    if (++n->stamp == 0)
    {
        memset(n->seen, 0, (size_t)n->cell_count * sizeof(*n->seen));
        memset(n->closed, 0, (size_t)n->cell_count * sizeof(*n->closed));
        n->stamp = 1;
    }
    unsigned int stamp = n->stamp;
    n->heap_count = 0;
    n->g[start] = 0;
    n->parent[start] = -1;
    n->seen[start] = stamp;
    heap_push(n, heuristic(n, start, goal), start);
    int best = start;
    float best_h = heuristic(n, start, goal);
    bool found = false;
    int expansions = 0;
    static const int ox[8] =
    {
        1, -1, 0, 0, 1, 1, -1, -1
    }
    , oz[8] =
    {
        0, 0, 1, -1, 1, -1, 1, -1
    }
    ;
    while (expansions < n->max_expansions)
    {
        int cell = heap_pop(n);
        if (cell < 0)
            break;
        if (n->closed[cell] == stamp)
            continue;
        n->closed[cell] = stamp;
        ++expansions;
        if (cell == goal)
        {
            found = true;
            break;
        }
        float h = heuristic(n, cell, goal);
        if (h < best_h)
        {
            best_h = h;
            best = cell;
        }
        int x = cell % n->width, z = cell / n->width;
        for (int d = 0; d < 8; ++d)
        {
            int nx = x + ox[d], nz = z + oz[d];
            if (!open_cell(n, nx, nz))
                continue;
            if (d >= 4 && (!open_cell(n, nx, z) || !open_cell(n, x, nz)))
                continue;
            int next = nz * n->width + nx;
            if (n->closed[next] == stamp)
                continue;
            float cost = n->g[cell] + (d >= 4 ? PLIB_NAV_SQRT2 : 1.0f);
            if (n->seen[next] != stamp || cost < n->g[next])
            {
                n->seen[next] = stamp;
                n->g[next] = cost;
                n->parent[next] = cell;
                heap_push(n, cost + heuristic(n, next, goal), next);
            }
        }
    }
    n->last_expansions = expansions;
    int end = found ? goal : best;
    if (end == start)
        return 0;
    int raw[PLIB_NAV_MAX_RAW_PATH], raw_count = 0;
    for (int cell = end; cell >= 0 && raw_count < PLIB_NAV_MAX_RAW_PATH; cell = n->parent[cell])
    {
        raw[raw_count++] = cell;
        if (cell == start)
            break;
    }
    if (raw_count == 0 || raw[raw_count - 1] != start)
        return 0;
    for (int l = 0, r = raw_count - 1; l < r; ++l, --r)
    {
        int swap = raw[l];
        raw[l] = raw[r];
        raw[r] = swap;
    }
    int count = 0, index = 1;
    Vector3 anchor = from;
    while (index < raw_count && count < max_points)
    {
        int reach = index;
        while (reach + 1 < raw_count &&
               line_walkable(grid, anchor, center(n, raw[reach + 1], from.y)))
            ++reach;
        Vector3 p = center(n, raw[reach], from.y);
        if (reach == raw_count - 1 && found)
            p = to;
        out[count++] = p;
        anchor = p;
        index = reach + 1;
    }
    if (complete)
        *complete = found && index >= raw_count;
    return count;
}
static int last_expansions(const plib_nav_grid_t *grid)
{
    plib_nav_impl_t *n = impl(grid);
    return n ? n->last_expansions : 0;
}

static const plib_navigation_api_t navigation_api =
{
    grid_init,     grid_shutdown, set_blocked,     build_components,
    walkable,      component_at,  component_count, nearest_walkable,
    line_walkable, find_path,     last_expansions
}
;
static const plib_plugin_desc_t navigation_desc =
{
    .abi_version = PLIB_PLUGIN_ABI_VERSION,
                                                  .name = PLIB_NAVIGATION_PLUGIN_NAME,
                                                  .version = PLIB_NAVIGATION_PLUGIN_VERSION,
                                                  .api = &navigation_api
                                                  }
                                                  ;
const plib_plugin_desc_t *plib_navigation_plugin_descriptor(void)
{
    return &navigation_desc;
}
