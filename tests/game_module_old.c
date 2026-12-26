/**
 * @file game_module_old.c
 * @brief A game on the older interface, as the games in raylib_remakes are.
 */

#include <stdio.h>

#include "game_plugin.h"
#include "petelib_game_module.h"

#define BUILD PLIB_RELOAD_VARIANT

static bool configure(const int argc, char **const argv, void *const state, plib_game_module_config_t *const config)
{
    (void)argc;

    ((old_game_state_t *)state)->record = (game_record_t *)(void *)argv[1];

    config->windowed = true;
    config->audio_device = true;
    config->width = 320;
    config->height = 200;
    config->target_fps = 60;
    snprintf(config->title, sizeof(config->title), "old");
    return config->exit_key == KEY_ESCAPE;
}

static bool init(void *const state)
{
    old_game_state_t *const game = (old_game_state_t *)state;

    if (BUILD == GAME_OLD_INIT_FAILS || game->record->refuse_all || game->frames != 0)
    {
        return false;
    }

    game->record->starts += 1;
    return true;
}

static bool frame(void *const state, const float delta_seconds)
{
    old_game_state_t *const game = (old_game_state_t *)state;

    (void)delta_seconds;

    game->frames += 1;
    game->record->build = BUILD;
    return !game->record->should_quit;
}

static void shutdown_game(void *const state)
{
    ((old_game_state_t *)state)->record->stops += 1;
}

static int exit_code(const void *const state)
{
    return (state != NULL) ? GAME_EXIT_CODE : 0;
}

static const plib_game_module_api_t api = {
    PLIB_GAME_MODULE_API_VERSION,
    1,
    sizeof(old_game_state_t) + (BUILD == GAME_OLD_SECOND ? 64 : 0),
    configure,
    init,
    frame,
    shutdown_game,
    exit_code,
};

PLIB_GAME_MODULE_DEFINE_ENTRY(&api)
