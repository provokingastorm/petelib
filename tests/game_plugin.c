/**
 * @file game_plugin.c
 * @brief A game with a behavior tree that test_game_host.c reloads while it runs.
 */

#include <string.h>

#include "game_plugin.h"

#define BUILD PLIB_RELOAD_VARIANT

static void enter_node(void *const context)
{
    ((game_state_t *)context)->node_enters += 1;
}

static plib_behavior_status_t update_node(void *const context, const float delta_seconds)
{
    game_state_t *const game = (game_state_t *)context;

    game->node_seconds += delta_seconds;
    game->record->act_build = BUILD;
    return PLIB_BEHAVIOR_STATUS_RUNNING;
}

static plib_result_t start(const plib_plugin_context_v2_t *const context)
{
    game_state_t *const game = (game_state_t *)context->state;
    const plib_game_host_t *const host = (const plib_game_host_t *)context->host;
    const plib_behavior_node_config_t node_config = { .name = "act", .enter = enter_node, .update = update_node };
    plib_game_config_t config = { .struct_size = sizeof(config), .is_windowed = true, .has_audio = true, .width = 320, .height = 200, .target_fps = 60, .title = "first" };
    int32_t node = 0;

    game->record = (game_record_t *)(void *)host->arguments[1];
    game->record->starts += 1;
    game->behavior = (const plib_behavior_api_t *)context->find_api(context, PLIB_BEHAVIOR_API_NAME, PLIB_BEHAVIOR_API_MAJOR, 0);

    if (game->behavior == NULL)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    if (host->open_window(&config) != PLIB_OK || game->behavior->tree_create(context->core, &game->tree) != PLIB_OK || game->behavior->tree_add_action(game->tree, &node_config, &node) != PLIB_OK || game->behavior->tree_set_root(game->tree, node) != PLIB_OK)
    {
        return PLIB_ERROR_PLATFORM;
    }

    return game->behavior->actor_create(context->core, game->tree, NULL, game, &game->actor);
}

static void stop(const plib_plugin_context_v2_t *const context)
{
    game_state_t *const game = (game_state_t *)context->state;

    game->record->stops += 1;
    game->behavior->actor_destroy(game->actor);
    game->behavior->tree_destroy(game->tree);
}

static plib_result_t suspend(const plib_plugin_context_v2_t *const context)
{
    ((game_state_t *)context->state)->record->suspends += 1;
    return PLIB_OK;
}

static plib_result_t resume(const plib_plugin_context_v2_t *const context)
{
    game_state_t *const game = (game_state_t *)context->state;
    const plib_game_host_t *const host = (const plib_game_host_t *)context->host;
    const plib_behavior_binding_t bindings[] = { { .name = "act", .enter = enter_node, .update = update_node } };
    const plib_game_config_t config = { .struct_size = sizeof(config), .is_windowed = true, .has_audio = true, .width = 320, .height = 200, .target_fps = 60, .title = "second" };

    game->record->resumes += 1;

    if (BUILD == GAME_RESUME_FAILS)
    {
        game->frames = -1;
        return PLIB_ERROR_CORRUPT_DATA;
    }

    if (host->open_window(&config) != PLIB_OK)
    {
        return PLIB_ERROR_PLATFORM;
    }

    return game->behavior->tree_bind(game->tree, bindings, 1);
}

static bool frame(void *const state, const float delta_seconds)
{
    game_state_t *const game = (game_state_t *)state;

    game->frames += 1;
    game->record->build = BUILD;
    game->behavior->actor_tick(game->actor, delta_seconds);
    return !game->record->should_quit;
}

static int32_t get_exit_code(const void *const state)
{
    return (state != NULL) ? GAME_EXIT_CODE : 0;
}

static const plib_game_api_t api = {
    .struct_size = sizeof(plib_game_api_t),
    .frame = frame,
    .get_exit_code = get_exit_code,
};

static const plib_plugin_requirement_v2_t requirements[] = {
    { PLIB_BEHAVIOR_API_NAME, PLIB_BEHAVIOR_API_MAJOR, 0 },
};

static const plib_plugin_desc_v2_t descriptor = {
    .abi_version = PLIB_PLUGIN_ABI_VERSION_2,
    .struct_size = sizeof(plib_plugin_desc_v2_t),
    .name = PLIB_GAME_PLUGIN_NAME,
    .api = &api,
    .api_size = sizeof(api),
    .api_major = PLIB_GAME_API_MAJOR,
    .api_minor = PLIB_GAME_API_MINOR,
    .state_size = sizeof(game_state_t),
    .state_version = 1,
    .requirements = requirements,
    .requirement_count = 1,
    .start = start,
    .stop = stop,
    .suspend = suspend,
    .resume = resume,
};

PLIB_PLUGIN_DEFINE_ENTRY(&descriptor)
