/**
 * @file petelib_game_module.c
 * @brief Wraps an older game module as the game plugin (see petelib_game_module.h).
 *
 * Linked into the game's library, so each build has its own copy of the
 * variables below.
 */

#include "petelib_game_module.h"

#include <stdio.h>
#include <string.h>

#include "petelib_game.h"

static const plib_game_module_api_t *module_api = NULL;
static bool is_running = false; /**< `init` ran and `shutdown` has not */

/** @brief Starts a new game in the state block. */
static plib_result_t run_module(const plib_plugin_context_v2_t *const context)
{
    const plib_game_host_t *const host = (const plib_game_host_t *)context->host;
    plib_game_module_config_t wanted;

    memset(context->state, 0, context->state_size);
    memset(&wanted, 0, sizeof(wanted));

    wanted.exit_key = KEY_ESCAPE;

    if (!module_api->configure(host->argument_count, host->arguments, context->state, &wanted))
    {
        context->core->log(PLIB_LOG_ERROR, PLIB_GAME_PLUGIN_NAME, "the game's configure function failed");
        return PLIB_ERROR_UNSUPPORTED;
    }

    plib_game_config_t config = {
        .struct_size = sizeof(config),
        .is_windowed = wanted.windowed,
        .has_audio = wanted.audio_device,
        .width = wanted.width,
        .height = wanted.height,
        .target_fps = wanted.target_fps,
        .exit_key = wanted.exit_key,
        .window_flags = wanted.window_flags,
    };

    snprintf(config.title, sizeof(config.title), "%s", wanted.title);

    const plib_result_t result = host->open_window(&config);

    if (result != PLIB_OK)
    {
        return result;
    }

    if (!module_api->init(context->state))
    {
        context->core->log(PLIB_LOG_ERROR, PLIB_GAME_PLUGIN_NAME, "the game's init function failed");
        return PLIB_ERROR_UNSUPPORTED;
    }

    is_running = true;
    return PLIB_OK;
}

static void stop(const plib_plugin_context_v2_t *const context)
{
    if (is_running)
    {
        is_running = false;
        module_api->shutdown(context->state);
    }
}

static plib_result_t suspend(const plib_plugin_context_v2_t *const context)
{
    stop(context);
    return PLIB_OK;
}

/** @brief Another state size.  Nothing to keep: `resume` starts a new game anyway. */
static plib_result_t migrate(const plib_plugin_context_v2_t *const context, const void *const old_state, const size_t old_size, const uint32_t old_version)
{
    (void)context;
    (void)old_state;
    (void)old_size;
    (void)old_version;
    return PLIB_OK;
}

static bool frame(void *const state, const float delta_seconds)
{
    return module_api->frame(state, delta_seconds);
}

static int32_t get_exit_code(const void *const state)
{
    return module_api->exit_code(state);
}

const plib_plugin_desc_v2_t *plib_game_module_get_plugin_desc(const plib_game_module_api_t *const api)
{
    static const plib_game_api_t game_api = {
        .struct_size = sizeof(plib_game_api_t),
        .frame = frame,
        .get_exit_code = get_exit_code,
    };
    static plib_plugin_desc_v2_t desc = {
        .abi_version = PLIB_PLUGIN_ABI_VERSION_2,
        .struct_size = sizeof(plib_plugin_desc_v2_t),
        .name = PLIB_GAME_PLUGIN_NAME,
        .api = &game_api,
        .api_size = sizeof(plib_game_api_t),
        .api_major = PLIB_GAME_API_MAJOR,
        .api_minor = PLIB_GAME_API_MINOR,
        .start = run_module,
        .stop = stop,
        .suspend = suspend,
        .resume = run_module,
        .migrate = migrate,
    };

    if (api == NULL || api->api_version != PLIB_GAME_MODULE_API_VERSION || api->configure == NULL || api->init == NULL || api->frame == NULL || api->shutdown == NULL || api->exit_code == NULL || api->state_size == 0)
    {
        return NULL;
    }

    module_api = api;
    desc.state_size = api->state_size;
    desc.state_version = (uint32_t)api->state_size; /* so that any size is taken */
    return &desc;
}
