#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"
#include "petelib_game_module.h"
#include "petelib_hot_reload.h"

#ifndef PLIB_GAME_MODULE_FILE
#error Define PLIB_GAME_MODULE_FILE to the shared game module filename.
#endif

#define PLIB_GAME_HOST_PATH_MAX 512

static bool accept_game_api(const void *raw_api, void *user)
{
    (void)user;
    const plib_game_module_api_t *api = (const plib_game_module_api_t *)raw_api;

    if (api == NULL || api->api_version != PLIB_GAME_MODULE_API_VERSION || api->configure == NULL ||
        api->init == NULL || api->frame == NULL || api->shutdown == NULL ||
        api->exit_code == NULL || api->state_size == 0)
    {
        TraceLog(LOG_ERROR, "HOT RELOAD: rejected game module API");
        return false;
    }

    return true;
}

static bool allocate_state(void **state, size_t *capacity, size_t required)
{
    if (*state != NULL && *capacity == required)
    {
        memset(*state, 0, required);
        return true;
    }

    void *replacement = calloc(1, required);

    if (replacement == NULL)
    {
        TraceLog(LOG_FATAL, "HOT RELOAD: could not allocate %zu bytes for game state", required);
        return false;
    }

    free(*state);

    *state = replacement;
    *capacity = required;
    return true;
}

static bool start_game(const plib_game_module_api_t *api, int argc, char **argv, void **state,
                       size_t *capacity, plib_game_module_config_t *config)
{
    if (!allocate_state(state, capacity, api->state_size))
    {
        return false;
    }

    memset(config, 0, sizeof(*config));

    config->exit_key = KEY_ESCAPE;

    if (!api->configure(argc, argv, *state, config))
    {
        TraceLog(LOG_ERROR, "HOT RELOAD: game configuration failed");
        return false;
    }

    if (config->windowed)
    {
        SetConfigFlags(config->window_flags);
        InitWindow(config->width, config->height, config->title);
        SetTargetFPS(config->target_fps);
        SetExitKey(config->exit_key);
    }

    if (config->audio_device)
    {
        InitAudioDevice();
    }

    if (!api->init(*state))
    {
        if (config->audio_device && IsAudioDeviceReady())
        {
            CloseAudioDevice();
        }

        if (config->windowed)
        {
            CloseWindow();
        }

        return false;
    }

    TraceLog(LOG_INFO, "HOT RELOAD: game started");
    return true;
}

int main(int argc, char **argv)
{
    char module_path[PLIB_GAME_HOST_PATH_MAX];
    snprintf(module_path, sizeof(module_path), "%s%s", GetApplicationDirectory(), PLIB_GAME_MODULE_FILE);
    plib_hot_module_t module;

    if (!plib_hot_module_load(&module, module_path, PLIB_GAME_MODULE_ENTRY_SYMBOL))
    {
        TraceLog(LOG_FATAL, "HOT RELOAD: %s", plib_hot_module_get_last_error());
        return 1;
    }

    plib_hot_module_set_accept(&module, accept_game_api, NULL);

    const plib_game_module_api_t *api = (const plib_game_module_api_t *)module.api;

    if (!accept_game_api(api, NULL))
    {
        plib_hot_module_unload(&module);
        return 1;
    }

    void *state = NULL;
    size_t state_capacity = 0;
    plib_game_module_config_t config;
    bool running = start_game(api, argc, argv, &state, &state_capacity, &config);

    if (!running)
    {
        free(state);
        plib_hot_module_unload(&module);
        return 1;
    }

    bool stopped_for_reload = false;
    int exit_code = 0;

    while (running)
    {
        if (config.windowed && WindowShouldClose())
        {
            break;
        }

        const bool was_stopped = stopped_for_reload;
        const int load_count = module.load_count;

        if (module.is_change_pending && !stopped_for_reload)
        {
            api->shutdown(state);

            stopped_for_reload = true;
        }

        const bool reloaded = plib_hot_module_poll(&module);
        const bool rejected = module.load_count != load_count && !reloaded;

        if (reloaded || rejected || (was_stopped && !module.is_change_pending))
        {
            api = (const plib_game_module_api_t *)module.api;

            if (!reloaded && rejected)
            {
                TraceLog(LOG_WARNING, "HOT RELOAD: build rejected; restarting current game module");
            }

            if (config.audio_device && IsAudioDeviceReady())
            {
                CloseAudioDevice();
            }

            if (config.windowed)
            {
                CloseWindow();
            }

            running = start_game(api, argc, argv, &state, &state_capacity, &config);
            stopped_for_reload = !running;

            if (!running)
            {
                TraceLog(LOG_FATAL, "HOT RELOAD: game failed to restart");
                break;
            }
        }

        if (!stopped_for_reload && !api->frame(state, config.windowed ? GetFrameTime() : 0.0f))
        {
            exit_code = api->exit_code(state);

            api->shutdown(state);

            running = false;
        }
        else if (stopped_for_reload && config.windowed)
        {
            PollInputEvents();
            WaitTime(0.02);
        }
    }

    if (running)
    {
        api->shutdown(state);
    }

    if (config.audio_device && IsAudioDeviceReady())
    {
        CloseAudioDevice();
    }

    if (config.windowed && IsWindowReady())
    {
        CloseWindow();
    }

    free(state);
    plib_hot_module_unload(&module);
    return exit_code;
}
