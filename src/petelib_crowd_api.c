/**
 * @file petelib_crowd_api.c
 * @brief Characters that walk around each other (see petelib_crowd_api.h).
 *
 * Every agent tries a fixed set of velocities and takes the best: close to the
 * one it wants, close to the one it has, and without a collision soon.  When it
 * predicts a collision it counts half of its own change of velocity, because the
 * other agent makes the other half; otherwise both would dodge back and forth.
 */

#define PETELIB_NO_DEPRECATED

#include <math.h>

#include "petelib_crowd_api.h"
#include "petelib_internal.h"
#include "petelib_navigation.h"

#define DEFAULT_LOOK_AHEAD 1.5f
#define MAX_NEIGHBORS 12
#define DIRECTION_COUNT 16
#define SPEED_COUNT 3
#define PUSH_ROUNDS 3
#define PUSH_SHARE 0.5f         /**< of an overlap, solved by each of the two */
#define WALL_SECONDS 0.4f       /**< how far ahead walls count */
#define STANDING_SHARE 0.2f     /**< of an agent's speed: slower ones count as standing */
#define IMPATIENCE 3.0f         /**< per second of waiting */
#define MAX_WAITING_SECONDS 10.0f
#define NO_COLLISION 1.0e9f
#define MAX_POSITION 1.0e9f
#define NO_AGENT (-1)
#define SLOT_BITS 16
#define SLOT_MASK 0xFFFFu

/* How much each thing counts when velocities are compared. */
#define WEIGHT_WANTED 2.0f
#define WEIGHT_CURRENT 0.75f
#define WEIGHT_SIDE 0.1f /**< passes on the right, so two that meet head-on don't both wait */
#define WEIGHT_COLLISION 2.5f
#define WEIGHT_WALL 20.0f

typedef struct agent_s
{
    plib_vec2_t position;
    plib_vec2_t velocity;
    plib_vec2_t wanted; /**< a velocity, or a point when it has a goal */
    plib_vec2_t next_velocity;
    plib_vec2_t push;
    float radius;
    float max_speed;
    float acceleration;
    float waiting_seconds; /**< it wanted to walk, but hardly could */
    uint32_t generation;
    int32_t next_in_bucket;
    bool is_used;
    bool has_goal;
} agent_t;

struct plib_crowd_s
{
    const plib_core_api_t *core;
    const plib_navigation_api_v2_t *navigation;
    const plib_navigation_grid_t *grid;
    agent_t *agents;
    int32_t *buckets; /**< the first agent of each, by position */
    int32_t max_agents;
    int32_t used_end; /**< no agent from here on */
    int32_t count;
    uint32_t bucket_mask;
    float bucket_size;
    float look_ahead;
};

typedef struct neighbor_s
{
    const agent_t *agent;
    float distance_squared;
} neighbor_t;

static float dot(const plib_vec2_t left, const plib_vec2_t right)
{
    return left.x * right.x + left.y * right.y;
}

static float cross(const plib_vec2_t left, const plib_vec2_t right)
{
    return left.x * right.y - left.y * right.x;
}

static plib_vec2_t subtract(const plib_vec2_t left, const plib_vec2_t right)
{
    return (plib_vec2_t){ left.x - right.x, left.y - right.y };
}

static plib_vec2_t add_scaled(const plib_vec2_t start, const plib_vec2_t offset, const float scale)
{
    return (plib_vec2_t){ start.x + offset.x * scale, start.y + offset.y * scale };
}

static float get_length(const plib_vec2_t vector)
{
    return sqrtf(dot(vector, vector));
}

static plib_vec2_t limit_length(const plib_vec2_t vector, const float limit)
{
    const float length = get_length(vector);

    return (length > limit) ? add_scaled((plib_vec2_t){ 0.0f, 0.0f }, vector, limit / length) : vector;
}

/** @brief Finite, and small enough to calculate with. */
static bool is_point(const plib_vec2_t point)
{
    return fabsf(point.x) <= MAX_POSITION && fabsf(point.y) <= MAX_POSITION;
}

/** @brief 0 or more, and not too large.  Written so that NaN fails too. */
static bool is_amount(const float value)
{
    return value >= 0.0f && value <= MAX_POSITION;
}

/* ========================================================================== */
/* Crowds and agents                                                          */
/* ========================================================================== */

static void destroy(plib_crowd_t *const crowd)
{
    if (crowd == NULL)
    {
        return;
    }

    crowd->core->release(crowd->agents);
    crowd->core->release(crowd->buckets);
    crowd->core->release(crowd);
}

static plib_result_t create(const plib_core_api_t *const core, const plib_crowd_config_t *const config, plib_crowd_t **const out_crowd)
{
    if (out_crowd != NULL)
    {
        *out_crowd = NULL;
    }

    if (core == NULL || config == NULL || out_crowd == NULL || config->struct_size < sizeof(*config))
    {
        return plib_internal_bad_call(core, PLIB_CROWD_API_NAME, "create: a pointer is NULL or struct_size is not set");
    }

    if (config->max_agents <= 0 || config->max_agents > PLIB_CROWD_MAX_AGENTS || !is_amount(config->look_ahead_seconds))
    {
        return plib_internal_bad_call(core, PLIB_CROWD_API_NAME, "create: max_agents or look_ahead_seconds is out of range");
    }

    plib_crowd_t *const crowd = (plib_crowd_t *)plib_internal_allocate(core, PLIB_CROWD_API_NAME, sizeof(*crowd));

    if (crowd == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    uint32_t bucket_count = 16;

    while (bucket_count < (uint32_t)config->max_agents * 2u)
    {
        bucket_count *= 2;
    }

    crowd->core = core;
    crowd->navigation = plib_navigation_get_api_v2();
    crowd->grid = config->grid;
    crowd->max_agents = config->max_agents;
    crowd->bucket_mask = bucket_count - 1;
    crowd->look_ahead = (config->look_ahead_seconds > 0.0f) ? config->look_ahead_seconds : DEFAULT_LOOK_AHEAD;
    crowd->agents = (agent_t *)plib_internal_allocate(core, PLIB_CROWD_API_NAME, (size_t)config->max_agents * sizeof(*crowd->agents));
    crowd->buckets = (int32_t *)plib_internal_allocate(core, PLIB_CROWD_API_NAME, (size_t)bucket_count * sizeof(*crowd->buckets));

    if (crowd->agents == NULL || crowd->buckets == NULL)
    {
        destroy(crowd);
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    *out_crowd = crowd;
    return PLIB_OK;
}

static agent_t *find_agent(const plib_crowd_t *const crowd, const plib_crowd_agent_t id)
{
    const int32_t slot = (int32_t)(id & SLOT_MASK) - 1;

    if (crowd == NULL || slot < 0 || slot >= crowd->used_end)
    {
        return NULL;
    }

    agent_t *const agent = &crowd->agents[slot];

    return (agent->is_used && agent->generation == id >> SLOT_BITS) ? agent : NULL;
}

static plib_result_t add_agent(plib_crowd_t *const crowd, const plib_crowd_agent_config_t *const config, plib_crowd_agent_t *const out_agent)
{
    if (out_agent != NULL)
    {
        *out_agent = PLIB_CROWD_NONE;
    }

    if (crowd == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (config == NULL || out_agent == NULL || config->struct_size < sizeof(*config) || !is_point(config->position) || !is_amount(config->radius) || config->radius <= 0.0f || !is_amount(config->max_speed) || !is_amount(config->acceleration))
    {
        return plib_internal_bad_call(crowd->core, PLIB_CROWD_API_NAME, "add_agent: a pointer is NULL or a value is out of range");
    }

    if (crowd->count >= crowd->max_agents)
    {
        return PLIB_ERROR_CAPACITY;
    }

    int32_t slot = 0;

    while (crowd->agents[slot].is_used)
    {
        slot += 1;
    }

    agent_t *const agent = &crowd->agents[slot];
    const uint32_t generation = (agent->generation + 1) & SLOT_MASK;

    *agent = (agent_t){ .position = config->position, .radius = config->radius, .max_speed = config->max_speed, .acceleration = config->acceleration, .generation = generation, .is_used = true };

    crowd->count += 1;
    crowd->used_end = (slot >= crowd->used_end) ? slot + 1 : crowd->used_end;
    *out_agent = (generation << SLOT_BITS) | (uint32_t)(slot + 1);
    return PLIB_OK;
}

static plib_result_t remove_agent(plib_crowd_t *const crowd, const plib_crowd_agent_t id)
{
    agent_t *const agent = find_agent(crowd, id);

    if (agent == NULL)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    agent->is_used = false;
    crowd->count -= 1;

    while (crowd->used_end > 0 && !crowd->agents[crowd->used_end - 1].is_used)
    {
        crowd->used_end -= 1;
    }

    return PLIB_OK;
}

static plib_result_t set_wanted(plib_crowd_t *const crowd, const plib_crowd_agent_t id, const plib_vec2_t wanted, const bool is_goal)
{
    agent_t *const agent = find_agent(crowd, id);

    if (agent == NULL)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    if (!is_point(wanted))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    agent->wanted = wanted;
    agent->has_goal = is_goal;
    return PLIB_OK;
}

static plib_result_t set_goal(plib_crowd_t *const crowd, const plib_crowd_agent_t id, const plib_vec2_t goal)
{
    return set_wanted(crowd, id, goal, true);
}

static plib_result_t set_velocity(plib_crowd_t *const crowd, const plib_crowd_agent_t id, const plib_vec2_t wanted_velocity)
{
    return set_wanted(crowd, id, wanted_velocity, false);
}

static plib_result_t set_position(plib_crowd_t *const crowd, const plib_crowd_agent_t id, const plib_vec2_t position, const plib_vec2_t velocity)
{
    agent_t *const agent = find_agent(crowd, id);

    if (agent == NULL)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    if (!is_point(position) || !is_point(velocity))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    agent->position = position;
    agent->velocity = velocity;
    return PLIB_OK;
}

static plib_result_t get_agent(const plib_crowd_t *const crowd, const plib_crowd_agent_t id, plib_crowd_agent_view_t *const out_view)
{
    if (out_view == NULL || out_view->struct_size < sizeof(*out_view))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const agent_t *const agent = find_agent(crowd, id);

    if (agent == NULL)
    {
        out_view->position = (plib_vec2_t){ 0.0f, 0.0f };
        out_view->velocity = out_view->position;
        out_view->is_at_goal = false;
        return PLIB_ERROR_NOT_FOUND;
    }

    out_view->position = agent->position;
    out_view->velocity = agent->velocity;
    out_view->is_at_goal = !agent->has_goal || get_length(subtract(agent->wanted, agent->position)) <= agent->radius * 0.1f;
    return PLIB_OK;
}

static int32_t get_agent_count(const plib_crowd_t *const crowd)
{
    return (crowd != NULL) ? crowd->count : 0;
}

/* ========================================================================== */
/* Neighbors                                                                  */
/* ========================================================================== */

static int32_t get_bucket_coordinate(const plib_crowd_t *const crowd, const float position)
{
    const float coordinate = floorf(position / crowd->bucket_size);

    return (int32_t)fmaxf(-MAX_POSITION, fminf(coordinate, MAX_POSITION));
}

static uint32_t get_bucket(const plib_crowd_t *const crowd, const int32_t x, const int32_t y)
{
    return ((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u) & crowd->bucket_mask;
}

/** @brief Sorts the agents into buckets as wide as `reach`, so all within reach are next door. */
static void fill_buckets(plib_crowd_t *const crowd, const float reach)
{
    crowd->bucket_size = reach;

    for (uint32_t bucket = 0; bucket <= crowd->bucket_mask; ++bucket)
    {
        crowd->buckets[bucket] = NO_AGENT;
    }

    /* Backwards, so that each list is in the order of the agents. */
    for (int32_t slot = crowd->used_end - 1; slot >= 0; --slot)
    {
        agent_t *const agent = &crowd->agents[slot];

        if (agent->is_used)
        {
            const uint32_t bucket = get_bucket(crowd, get_bucket_coordinate(crowd, agent->position.x), get_bucket_coordinate(crowd, agent->position.y));

            agent->next_in_bucket = crowd->buckets[bucket];
            crowd->buckets[bucket] = slot;
        }
    }
}

/** @brief Adds one to a list of the nearest, sorted by distance. */
static int32_t add_neighbor(neighbor_t *const neighbors, int32_t count, const agent_t *const other, const float distance_squared)
{
    if (count == MAX_NEIGHBORS)
    {
        if (distance_squared >= neighbors[count - 1].distance_squared)
        {
            return count;
        }

        count -= 1;
    }

    int32_t place = count;

    while (place > 0 && neighbors[place - 1].distance_squared > distance_squared)
    {
        neighbors[place] = neighbors[place - 1];
        place -= 1;
    }

    neighbors[place] = (neighbor_t){ other, distance_squared };
    return count + 1;
}

/** @brief Finds the nearest agents within one bucket's width.  @return How many. */
static int32_t find_neighbors(const plib_crowd_t *const crowd, const agent_t *const agent, neighbor_t *const out_neighbors)
{
    const int32_t bucket_x = get_bucket_coordinate(crowd, agent->position.x);
    const int32_t bucket_y = get_bucket_coordinate(crowd, agent->position.y);
    const float reach_squared = crowd->bucket_size * crowd->bucket_size;
    int32_t count = 0;

    for (int32_t y = bucket_y - 1; y <= bucket_y + 1; ++y)
    {
        for (int32_t x = bucket_x - 1; x <= bucket_x + 1; ++x)
        {
            for (int32_t slot = crowd->buckets[get_bucket(crowd, x, y)]; slot != NO_AGENT; slot = crowd->agents[slot].next_in_bucket)
            {
                const agent_t *const other = &crowd->agents[slot];
                const plib_vec2_t offset = subtract(other->position, agent->position);
                const float distance_squared = dot(offset, offset);

                /* Two places can share a bucket, so an agent is only taken at its own place. */
                const bool is_here = get_bucket_coordinate(crowd, other->position.x) == x && get_bucket_coordinate(crowd, other->position.y) == y;

                if (other != agent && is_here && distance_squared < reach_squared)
                {
                    count = add_neighbor(out_neighbors, count, other, distance_squared);
                }
            }
        }
    }

    return count;
}

/* ========================================================================== */
/* Choosing a velocity                                                        */
/* ========================================================================== */

/** @brief What an agent would do if it were alone. */
static plib_vec2_t get_wanted_velocity(const agent_t *const agent, const float delta_seconds)
{
    if (!agent->has_goal)
    {
        return limit_length(agent->wanted, agent->max_speed);
    }

    const plib_vec2_t offset = subtract(agent->wanted, agent->position);
    const float distance = get_length(offset);

    if (distance <= 0.0f)
    {
        return (plib_vec2_t){ 0.0f, 0.0f };
    }

    /* Not past the goal in this step, and slow enough to stop there. */
    float speed = fminf(agent->max_speed, distance / delta_seconds);

    if (agent->acceleration > 0.0f)
    {
        speed = fminf(speed, sqrtf(2.0f * agent->acceleration * distance));
    }

    return add_scaled((plib_vec2_t){ 0.0f, 0.0f }, offset, speed / distance);
}

/** @brief When two discs touch.  `velocity` is how fast the first comes closer to the second. */
static float get_collision_seconds(const plib_vec2_t offset, const plib_vec2_t velocity, const float reach)
{
    const float approach = dot(offset, velocity);
    const float gap = dot(offset, offset) - reach * reach;

    if (approach <= 0.0f)
    {
        return NO_COLLISION;
    }

    if (gap <= 0.0f)
    {
        return 0.0f;
    }

    const float speed_squared = dot(velocity, velocity);
    const float discriminant = approach * approach - speed_squared * gap;

    return (discriminant > 0.0f) ? gap / (approach + sqrtf(discriminant)) : NO_COLLISION;
}

/** @brief The first collision with a neighbor at this velocity, in seconds. */
static float find_collision(const agent_t *const agent, const plib_vec2_t velocity, const neighbor_t *const neighbors, const int32_t neighbor_count)
{
    const float arrival_seconds = agent->has_goal ? get_length(subtract(agent->wanted, agent->position)) / agent->max_speed : NO_COLLISION;
    float soonest = NO_COLLISION;

    for (int32_t index = 0; index < neighbor_count; ++index)
    {
        const agent_t *const other = neighbors[index].agent;
        plib_vec2_t relative = subtract(velocity, other->velocity);

        if (other->max_speed > 0.0f)
        {
            relative = add_scaled(subtract(velocity, agent->velocity), subtract(velocity, other->velocity), 1.0f);
        }

        const float seconds = get_collision_seconds(subtract(other->position, agent->position), relative, agent->radius + other->radius);

        /* Somebody standing behind the goal isn't in the way: the agent stops before that. */
        const bool is_behind_goal = seconds > arrival_seconds && get_length(other->velocity) < agent->max_speed * STANDING_SHARE;

        soonest = is_behind_goal ? soonest : fminf(soonest, seconds);
    }

    return soonest;
}

static bool is_way_open(const plib_crowd_t *const crowd, const plib_vec2_t from, const plib_vec2_t to)
{
    return crowd->grid == NULL || crowd->navigation->is_line_walkable(crowd->grid, (plib_vec3_t){ from.x, 0.0f, from.y }, (plib_vec3_t){ to.x, 0.0f, to.y });
}

static bool is_open(const plib_crowd_t *const crowd, const plib_vec2_t point)
{
    return crowd->grid == NULL || crowd->navigation->is_walkable(crowd->grid, point.x, point.y);
}

/** @brief How bad a velocity is.  Lower is better. */
static float score_velocity(const plib_crowd_t *const crowd, const agent_t *const agent, const plib_vec2_t velocity, const plib_vec2_t wanted, const neighbor_t *const neighbors, const int32_t neighbor_count, const float best)
{
    float score = WEIGHT_WANTED * get_length(subtract(velocity, wanted)) + WEIGHT_CURRENT * get_length(subtract(velocity, agent->velocity));

    if (cross(wanted, velocity) < 0.0f)
    {
        score += WEIGHT_SIDE * agent->max_speed;
    }

    if (score >= best)
    {
        return score;
    }

    const float collision_seconds = find_collision(agent, velocity, neighbors, neighbor_count);

    if (collision_seconds < crowd->look_ahead)
    {
        const float weight = WEIGHT_COLLISION * agent->max_speed / (1.0f + IMPATIENCE * agent->waiting_seconds);

        score += weight / (0.1f + collision_seconds / crowd->look_ahead) - weight / 1.1f;
    }

    if (score < best && !is_way_open(crowd, agent->position, add_scaled(agent->position, velocity, WALL_SECONDS)))
    {
        score += WEIGHT_WALL * agent->max_speed;
    }

    return score;
}

static plib_vec2_t choose_velocity(const plib_crowd_t *const crowd, const agent_t *const agent, const float delta_seconds)
{
    static const float cosines[DIRECTION_COUNT] = { 1.0f, 0.92388f, 0.70711f, 0.38268f, 0.0f, -0.38268f, -0.70711f, -0.92388f, -1.0f, -0.92388f, -0.70711f, -0.38268f, 0.0f, 0.38268f, 0.70711f, 0.92388f };
    const plib_vec2_t wanted = get_wanted_velocity(agent, delta_seconds);
    neighbor_t neighbors[MAX_NEIGHBORS];
    const int32_t neighbor_count = find_neighbors(crowd, agent, neighbors);
    const bool is_free = find_collision(agent, wanted, neighbors, neighbor_count) >= crowd->look_ahead;

    /* Most agents, most of the time.  A wall is then the path's business: see `move`. */
    if (is_free)
    {
        return wanted;
    }

    const float wanted_speed = get_length(wanted);
    const plib_vec2_t forward = (wanted_speed > 0.0f) ? add_scaled((plib_vec2_t){ 0.0f, 0.0f }, wanted, 1.0f / wanted_speed) : (plib_vec2_t){ 1.0f, 0.0f };
    plib_vec2_t best = { 0.0f, 0.0f };
    float best_score = score_velocity(crowd, agent, best, wanted, neighbors, neighbor_count, INFINITY);
    const float wanted_score = score_velocity(crowd, agent, wanted, wanted, neighbors, neighbor_count, best_score);

    if (wanted_score < best_score)
    {
        best = wanted;
        best_score = wanted_score;
    }

    for (int direction = 0; direction < DIRECTION_COUNT; ++direction)
    {
        const float cosine = cosines[direction];
        const float sine = cosines[(direction + DIRECTION_COUNT * 3 / 4) % DIRECTION_COUNT];
        const plib_vec2_t heading = { forward.x * cosine - forward.y * sine, forward.x * sine + forward.y * cosine };

        for (int step = 1; step <= SPEED_COUNT; ++step)
        {
            const plib_vec2_t velocity = add_scaled((plib_vec2_t){ 0.0f, 0.0f }, heading, agent->max_speed * (float)step / (float)SPEED_COUNT);
            const float score = score_velocity(crowd, agent, velocity, wanted, neighbors, neighbor_count, best_score);

            if (score < best_score)
            {
                best = velocity;
                best_score = score;
            }
        }
    }

    return best;
}

/* ========================================================================== */
/* Moving                                                                     */
/* ========================================================================== */

/** @brief Moves an agent, along a wall when one is in the way.  @return The way it really went. */
static plib_vec2_t move(const plib_crowd_t *const crowd, agent_t *const agent, const plib_vec2_t offset)
{
    const plib_vec2_t start = agent->position;
    const plib_vec2_t targets[] = { add_scaled(start, offset, 1.0f), { start.x + offset.x, start.y }, { start.x, start.y + offset.y } };

    /* One that stands in a wall may go anywhere, or it would be stuck. */
    const bool is_stuck = !is_open(crowd, start);

    for (int index = 0; index < 3; ++index)
    {
        if (is_point(targets[index]) && (is_stuck || is_way_open(crowd, start, targets[index])))
        {
            agent->position = targets[index];
            break;
        }
    }

    return subtract(agent->position, start);
}

/** @brief Notes how far overlapping agents must move apart.  @return Is there any overlap? */
static bool find_pushes(plib_crowd_t *const crowd)
{
    bool is_any = false;

    for (int32_t slot = 0; slot < crowd->used_end; ++slot)
    {
        agent_t *const agent = &crowd->agents[slot];
        neighbor_t neighbors[MAX_NEIGHBORS];

        agent->push = (plib_vec2_t){ 0.0f, 0.0f };

        if (!agent->is_used || agent->max_speed <= 0.0f)
        {
            continue;
        }

        const int32_t neighbor_count = find_neighbors(crowd, agent, neighbors);

        for (int32_t index = 0; index < neighbor_count; ++index)
        {
            const agent_t *const other = neighbors[index].agent;
            const float distance = sqrtf(neighbors[index].distance_squared);
            const float overlap = agent->radius + other->radius - distance;

            if (overlap <= 0.0f)
            {
                continue;
            }

            /* On the same spot any way will do, as long as the two disagree. */
            const plib_vec2_t away = (distance > 0.0f) ? add_scaled((plib_vec2_t){ 0.0f, 0.0f }, subtract(agent->position, other->position), 1.0f / distance) : (plib_vec2_t){ (agent < other) ? -1.0f : 1.0f, 0.0f };
            const float share = (other->max_speed > 0.0f) ? PUSH_SHARE : 1.0f;

            agent->push = add_scaled(agent->push, away, overlap * share);
            is_any = true;
        }
    }

    return is_any;
}

static void push_apart(plib_crowd_t *const crowd, const float reach)
{
    for (int round = 0; round < PUSH_ROUNDS; ++round)
    {
        fill_buckets(crowd, reach);

        if (!find_pushes(crowd))
        {
            return;
        }

        for (int32_t slot = 0; slot < crowd->used_end; ++slot)
        {
            agent_t *const agent = &crowd->agents[slot];

            if (agent->is_used && agent->max_speed > 0.0f)
            {
                move(crowd, agent, limit_length(agent->push, agent->radius));
            }
        }
    }
}

/**
 * @brief Counts how long an agent is held up.
 *
 * When everybody waits for everybody else, somebody has to push.  The agents lose their patience
 * at different speeds, so that they don't all start at the same moment.
 */
static void update_waiting(agent_t *const agent, const int32_t slot, const float delta_seconds)
{
    const plib_vec2_t offset = agent->has_goal ? subtract(agent->wanted, agent->position) : agent->wanted;
    const float wanted_speed = fminf(get_length(offset), agent->max_speed);
    const bool is_held_up = get_length(agent->velocity) < wanted_speed * STANDING_SHARE;
    const float pace = 0.5f + (float)(slot % 8) / 8.0f;
    const float change = is_held_up ? delta_seconds * pace : -delta_seconds * 2.0f;

    agent->waiting_seconds = fmaxf(0.0f, fminf(agent->waiting_seconds + change, MAX_WAITING_SECONDS));
}

static plib_result_t update(plib_crowd_t *const crowd, const float delta_seconds)
{
    float largest_radius = 0.0f;
    float highest_speed = 0.0f;

    if (crowd == NULL || !is_amount(delta_seconds))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    for (int32_t slot = 0; slot < crowd->used_end; ++slot)
    {
        const agent_t *const agent = &crowd->agents[slot];

        if (agent->is_used)
        {
            largest_radius = fmaxf(largest_radius, agent->radius);
            highest_speed = fmaxf(highest_speed, agent->max_speed);
        }
    }

    if (delta_seconds <= 0.0f || largest_radius <= 0.0f)
    {
        return PLIB_OK;
    }

    fill_buckets(crowd, 2.0f * largest_radius + highest_speed * crowd->look_ahead);

    /* First everybody chooses, then everybody moves, so the order doesn't matter. */
    for (int32_t slot = 0; slot < crowd->used_end; ++slot)
    {
        agent_t *const agent = &crowd->agents[slot];

        if (agent->is_used && agent->max_speed > 0.0f)
        {
            const plib_vec2_t chosen = choose_velocity(crowd, agent, delta_seconds);
            const plib_vec2_t change = subtract(chosen, agent->velocity);

            agent->next_velocity = (agent->acceleration > 0.0f) ? add_scaled(agent->velocity, limit_length(change, agent->acceleration * delta_seconds), 1.0f) : chosen;
        }
    }

    for (int32_t slot = 0; slot < crowd->used_end; ++slot)
    {
        agent_t *const agent = &crowd->agents[slot];

        if (agent->is_used && agent->max_speed > 0.0f)
        {
            const plib_vec2_t moved = move(crowd, agent, add_scaled((plib_vec2_t){ 0.0f, 0.0f }, agent->next_velocity, delta_seconds));

            agent->velocity = add_scaled((plib_vec2_t){ 0.0f, 0.0f }, moved, 1.0f / delta_seconds);
            update_waiting(agent, slot, delta_seconds);
        }
    }

    push_apart(crowd, 2.0f * largest_radius);
    return PLIB_OK;
}

static const plib_crowd_api_t crowd_api = {
    .struct_size = sizeof(plib_crowd_api_t),
    .create = create,
    .destroy = destroy,
    .add_agent = add_agent,
    .remove_agent = remove_agent,
    .set_goal = set_goal,
    .set_velocity = set_velocity,
    .set_position = set_position,
    .update = update,
    .get_agent = get_agent,
    .get_agent_count = get_agent_count,
};

static const plib_plugin_requirement_v2_t requirements[] = {
    { PLIB_NAVIGATION_API_NAME, PLIB_NAVIGATION_API_MAJOR, 0 },
};

PLIB_INTERNAL_DEFINE_PLUGIN(crowd, CROWD, crowd_api, requirements, sizeof(requirements) / sizeof(requirements[0]))
