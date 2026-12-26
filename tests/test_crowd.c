/**
 * @file test_crowd.c
 * @brief Checks that agents get where they want to go, without walking through each other.
 */

#define PETELIB_NO_DEPRECATED

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "petelib_core.h"
#include "petelib_crowd_api.h"
#include "petelib_navigation.h"

#include "check.h"

#define STEP (1.0f / 60.0f)
#define RADIUS 0.4f
#define MAX_TEST_AGENTS 1000

static int checks_run = 0;
static int checks_failed = 0;

static const plib_core_api_t *core = NULL;
static const plib_crowd_api_t *api = NULL;
static plib_crowd_agent_t agents[MAX_TEST_AGENTS];

static void ignore_log(void *const user, const plib_log_level_t level, const char *const module, const char *const message)
{
    (void)user;
    (void)level;
    (void)module;
    (void)message;
}

static plib_crowd_t *make_crowd(const int32_t max_agents, const plib_navigation_grid_t *const grid)
{
    const plib_crowd_config_t config = { .struct_size = sizeof(config), .max_agents = max_agents, .grid = grid };
    plib_crowd_t *crowd = NULL;

    CHECK(api->create(core, &config, &crowd) == PLIB_OK);
    return crowd;
}

static plib_crowd_agent_t add(plib_crowd_t *const crowd, const float x, const float y, const float max_speed)
{
    const plib_crowd_agent_config_t config = { .struct_size = sizeof(config), .position = { x, y }, .radius = RADIUS, .max_speed = max_speed, .acceleration = 20.0f };
    plib_crowd_agent_t agent = PLIB_CROWD_NONE;

    CHECK(api->add_agent(crowd, &config, &agent) == PLIB_OK && agent != PLIB_CROWD_NONE);
    return agent;
}

static plib_crowd_agent_view_t look(const plib_crowd_t *const crowd, const plib_crowd_agent_t agent)
{
    plib_crowd_agent_view_t view = { .struct_size = sizeof(view) };

    api->get_agent(crowd, agent, &view);
    return view;
}

/** @brief The smallest distance between two of the first `count` agents. */
static float get_smallest_gap(const plib_crowd_t *const crowd, const int32_t count)
{
    float smallest = 1.0e9f;

    for (int32_t left = 0; left < count; ++left)
    {
        const plib_vec2_t position = look(crowd, agents[left]).position;

        for (int32_t right = left + 1; right < count; ++right)
        {
            const plib_vec2_t other = look(crowd, agents[right]).position;

            smallest = fminf(smallest, hypotf(other.x - position.x, other.y - position.y));
        }
    }

    return smallest;
}

/** @brief Runs until everybody has arrived.  @return Seconds, or -1 after `limit`. */
static float run_until_arrived(plib_crowd_t *const crowd, const int32_t count, const float limit, float *const out_smallest_gap)
{
    *out_smallest_gap = 1.0e9f;

    for (float seconds = 0.0f; seconds < limit; seconds += STEP)
    {
        int32_t arrived = 0;

        api->update(crowd, STEP);

        *out_smallest_gap = fminf(*out_smallest_gap, get_smallest_gap(crowd, count));

        for (int32_t index = 0; index < count; ++index)
        {
            arrived += look(crowd, agents[index]).is_at_goal;
        }

        if (arrived == count)
        {
            return seconds;
        }
    }

    return -1.0f;
}

static void test_alone(void)
{
    plib_crowd_t *const crowd = make_crowd(1, NULL);
    float gap = 0.0f;
    float fastest = 0.0f;

    agents[0] = add(crowd, 0.0f, 0.0f, 3.0f);
    CHECK(look(crowd, agents[0]).is_at_goal);
    CHECK(api->set_goal(crowd, agents[0], (plib_vec2_t){ 6.0f, 0.0f }) == PLIB_OK && !look(crowd, agents[0]).is_at_goal);

    const float seconds = run_until_arrived(crowd, 1, 10.0f, &gap);

    CHECK(seconds > 2.0f && seconds < 2.6f);
    CHECK(fabsf(look(crowd, agents[0]).position.y) < 0.001f);

    for (int step = 0; step < 60; ++step)
    {
        api->update(crowd, STEP);
    }

    const plib_crowd_agent_view_t rest = look(crowd, agents[0]);

    CHECK(fabsf(rest.position.x - 6.0f) < 0.01f && hypotf(rest.velocity.x, rest.velocity.y) < 0.05f);

    /* A velocity instead of a goal: limited to the agent's speed. */
    api->set_velocity(crowd, agents[0], (plib_vec2_t){ 0.0f, 100.0f });

    for (int step = 0; step < 60; ++step)
    {
        api->update(crowd, STEP);

        fastest = fmaxf(fastest, look(crowd, agents[0]).velocity.y);
    }

    CHECK(fastest > 2.99f && fastest < 3.01f);
    api->destroy(crowd);
}

static void test_meeting(void)
{
    plib_crowd_t *const crowd = make_crowd(16, NULL);
    float gap = 0.0f;

    agents[0] = add(crowd, -5.0f, 0.0f, 3.0f);
    agents[1] = add(crowd, 5.0f, 0.0f, 3.0f);
    api->set_goal(crowd, agents[0], (plib_vec2_t){ 5.0f, 0.0f });
    api->set_goal(crowd, agents[1], (plib_vec2_t){ -5.0f, 0.0f });

    const float seconds = run_until_arrived(crowd, 2, 20.0f, &gap);

    printf("  head-on: %.1f s, gap %.2f\n", (double)seconds, (double)gap);
    CHECK(seconds > 0.0f && seconds < 5.5f);
    CHECK(gap >= RADIUS * 2.0f * 0.98f);
    api->destroy(crowd);

    /* Everybody on a circle wants to be on the other side. */
    plib_crowd_t *const circle = make_crowd(16, NULL);

    for (int index = 0; index < 16; ++index)
    {
        const float angle = (float)index * 6.2831853f / 16.0f;

        agents[index] = add(circle, 6.0f * cosf(angle), 6.0f * sinf(angle), 3.0f);
        api->set_goal(circle, agents[index], (plib_vec2_t){ -6.0f * cosf(angle), -6.0f * sinf(angle) });
    }

    const float circle_seconds = run_until_arrived(circle, 16, 40.0f, &gap);

    printf("  circle of 16: %.1f s, gap %.2f\n", (double)circle_seconds, (double)gap);
    CHECK(circle_seconds > 0.0f && circle_seconds < 20.0f);
    CHECK(gap >= RADIUS * 2.0f * 0.8f);
    api->destroy(circle);
}

/** @brief The player isn't pushed, and guards walk around where the player goes. */
static void test_player(void)
{
    plib_crowd_t *const crowd = make_crowd(2, NULL);
    float gap = 0.0f;

    agents[0] = add(crowd, -5.0f, 0.05f, 3.0f);
    agents[1] = add(crowd, 0.0f, 0.0f, 0.0f);
    api->set_goal(crowd, agents[0], (plib_vec2_t){ 5.0f, 0.0f });
    CHECK(run_until_arrived(crowd, 2, 20.0f, &gap) > 0.0f);
    CHECK(gap >= RADIUS * 2.0f * 0.98f);
    CHECK(look(crowd, agents[1]).position.x == 0.0f && look(crowd, agents[1]).position.y == 0.0f);

    /* Put on top of a guard: only the guard gives way. */
    const plib_vec2_t position = look(crowd, agents[0]).position;

    CHECK(api->set_position(crowd, agents[1], position, (plib_vec2_t){ 0.0f, 0.0f }) == PLIB_OK);
    api->update(crowd, STEP);
    api->update(crowd, STEP);
    api->update(crowd, STEP);
    CHECK(look(crowd, agents[1]).position.x == position.x);
    CHECK(get_smallest_gap(crowd, 2) > RADIUS * 1.9f);
    api->destroy(crowd);
}

static void test_walls(void)
{
    const plib_navigation_api_v2_t *const navigation = plib_navigation_get_api_v2();
    const plib_navigation_grid_config_t config = { .struct_size = sizeof(config), .width = 40, .height = 40, .cell_size = 0.5f };
    plib_navigation_grid_t *grid = NULL;
    bool is_always_open = true;
    float gap = 0.0f;

    CHECK(navigation->grid_create(core, &config, &grid) == PLIB_OK);

    /* A corridor of 4 x 20, between two walls. */
    for (int32_t x = 0; x < 40; ++x)
    {
        for (int32_t z = 0; z < 40; ++z)
        {
            navigation->grid_set_blocked(grid, x, z, z < 16 || z >= 24);
        }
    }

    plib_crowd_t *const crowd = make_crowd(20, grid);

    for (int index = 0; index < 20; ++index)
    {
        const bool is_left = index < 10;
        const float x = (is_left ? 1.0f : 15.0f) + (float)(index % 5);
        const float y = (index % 10 < 5) ? 9.0f : 11.0f;

        agents[index] = add(crowd, x, y, 3.0f);
        api->set_goal(crowd, agents[index], (plib_vec2_t){ is_left ? x + 14.0f : x - 14.0f, y });
    }

    for (int step = 0; step < 60 * 30; ++step)
    {
        api->update(crowd, STEP);

        for (int index = 0; index < 20; ++index)
        {
            const plib_vec2_t position = look(crowd, agents[index]).position;

            is_always_open = is_always_open && navigation->is_walkable(grid, position.x, position.y);
        }
    }

    CHECK(is_always_open);

    const float seconds = run_until_arrived(crowd, 20, 1.0f, &gap);

    CHECK(seconds >= 0.0f);

    /* Slides along a wall, and gets out of one. */
    api->set_position(crowd, agents[0], (plib_vec2_t){ 2.0f, 2.0f }, (plib_vec2_t){ 0.0f, 0.0f });
    api->set_goal(crowd, agents[0], (plib_vec2_t){ 2.0f, 10.0f });

    for (int step = 0; step < 60 * 20; ++step)
    {
        api->update(crowd, STEP);
    }

    CHECK(navigation->is_walkable(grid, look(crowd, agents[0]).position.x, look(crowd, agents[0]).position.y));
    api->destroy(crowd);
    navigation->grid_destroy(grid);
}

/** @brief Fills a crowd with agents that all want to cross the middle. */
static void fill(plib_crowd_t *const crowd, const int32_t count, const float spacing)
{
    const int32_t side = (int32_t)ceilf(sqrtf((float)count));

    for (int32_t index = 0; index < count; ++index)
    {
        const float x = (float)(index % side) * spacing;
        const float y = (float)(index / side) * spacing;

        agents[index] = add(crowd, x, y, 3.0f);
        api->set_goal(crowd, agents[index], (plib_vec2_t){ (float)side * spacing - x, (float)side * spacing - y });
    }
}

static void test_many(void)
{
    plib_vec2_t first[100];
    bool is_same = true;

    /* The same every time. */
    for (int round = 0; round < 2; ++round)
    {
        plib_crowd_t *const crowd = make_crowd(100, NULL);

        fill(crowd, 100, 1.5f);

        for (int step = 0; step < 120; ++step)
        {
            api->update(crowd, STEP);
        }

        for (int index = 0; index < 100; ++index)
        {
            const plib_vec2_t position = look(crowd, agents[index]).position;

            is_same = is_same && (round == 0 || memcmp(&first[index], &position, sizeof(position)) == 0);
            first[index] = position;
        }

        api->destroy(crowd);
    }

    CHECK(is_same);

    plib_crowd_t *const crowd = make_crowd(MAX_TEST_AGENTS, NULL);

    fill(crowd, MAX_TEST_AGENTS, 1.5f);

    const double start = core->time_seconds();

    for (int step = 0; step < 60; ++step)
    {
        api->update(crowd, STEP);
    }

    printf("  %d agents: %.2f ms per update\n", MAX_TEST_AGENTS, (core->time_seconds() - start) * 1000.0 / 60.0);
    CHECK(get_smallest_gap(crowd, MAX_TEST_AGENTS) > RADIUS);
    api->destroy(crowd);

    /* All on one spot. */
    plib_crowd_t *const pile = make_crowd(9, NULL);

    for (int index = 0; index < 9; ++index)
    {
        agents[index] = add(pile, 1.0f, 1.0f, 3.0f);
    }

    for (int step = 0; step < 240; ++step)
    {
        api->update(pile, STEP);
    }

    CHECK(get_smallest_gap(pile, 9) > RADIUS * 1.8f);
    api->destroy(pile);
}

static void test_mistakes(void)
{
    const plib_crowd_config_t no_agents = { .struct_size = sizeof(no_agents) };
    const plib_crowd_config_t no_size = { .max_agents = 4 };
    const plib_crowd_agent_config_t no_radius = { .struct_size = sizeof(no_radius), .max_speed = 1.0f };
    const plib_crowd_agent_config_t nowhere = { .struct_size = sizeof(nowhere), .radius = 1.0f, .position = { NAN, 0.0f } };
    const plib_crowd_agent_config_t good = { .struct_size = sizeof(good), .radius = 1.0f, .max_speed = 1.0f };
    plib_crowd_agent_view_t view = { .struct_size = sizeof(view) };
    plib_crowd_t *refused = NULL;
    plib_crowd_agent_t agent = 5;

    CHECK(api->create(core, NULL, &refused) == PLIB_ERROR_INVALID_ARGUMENT && refused == NULL);
    CHECK(api->create(core, &no_agents, &refused) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->create(core, &no_size, &refused) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->create(NULL, &no_size, &refused) == PLIB_ERROR_INVALID_ARGUMENT);

    plib_crowd_t *const crowd = make_crowd(2, NULL);

    CHECK(api->add_agent(crowd, &no_radius, &agent) == PLIB_ERROR_INVALID_ARGUMENT && agent == PLIB_CROWD_NONE);
    CHECK(api->add_agent(crowd, &nowhere, &agent) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->add_agent(NULL, &good, &agent) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->update(crowd, STEP) == PLIB_OK); /* nobody there */

    const plib_crowd_agent_t first = add(crowd, 0.0f, 0.0f, 1.0f);
    const plib_crowd_agent_t second = add(crowd, 9.0f, 0.0f, 1.0f);

    CHECK(api->add_agent(crowd, &good, &agent) == PLIB_ERROR_CAPACITY);
    CHECK(api->remove_agent(crowd, first) == PLIB_OK && api->remove_agent(crowd, first) == PLIB_ERROR_NOT_FOUND);
    CHECK(api->get_agent_count(crowd) == 1 && api->get_agent_count(NULL) == 0);

    /* The place is used again, but the old handle stays invalid. */
    const plib_crowd_agent_t third = add(crowd, 3.0f, 0.0f, 1.0f);

    CHECK(third != first && api->set_goal(crowd, first, (plib_vec2_t){ 1.0f, 1.0f }) == PLIB_ERROR_NOT_FOUND);
    CHECK(api->get_agent(crowd, first, &view) == PLIB_ERROR_NOT_FOUND && !view.is_at_goal);
    CHECK(api->get_agent(crowd, second, &view) == PLIB_OK && view.position.x == 9.0f);
    CHECK(api->get_agent(crowd, second, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->set_goal(crowd, second, (plib_vec2_t){ INFINITY, 1.0f }) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->set_position(crowd, second, (plib_vec2_t){ 1.0f, NAN }, (plib_vec2_t){ 0.0f, 0.0f }) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->update(crowd, -1.0f) == PLIB_ERROR_INVALID_ARGUMENT && api->update(crowd, NAN) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->update(NULL, STEP) == PLIB_ERROR_INVALID_ARGUMENT && api->update(crowd, 0.0f) == PLIB_OK);
    api->destroy(crowd);
    api->destroy(NULL);
}

int main(void)
{
    const plib_core_config_t core_config = { .struct_size = sizeof(core_config), .log = ignore_log };

    plib_core_init(&core_config);

    core = plib_core_get_api();
    api = plib_crowd_get_api();

    test_alone();
    test_meeting();
    test_player();
    test_walls();
    test_many();
    test_mistakes();
    CHECK(plib_core_shutdown() == 0);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return checks_failed != 0;
}
