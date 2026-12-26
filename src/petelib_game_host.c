/**
 * @file petelib_game_host.c
 * @brief The program that runs a game plugin and reloads it when it is rebuilt.
 *
 * Built by petelib_add_game_host.  It owns the window and the state, so both
 * outlive the game's code.
 */

#include <stdio.h>
#include <string.h>

#include "raylib.h"
#include "petelib_builtin.h"
#include "petelib_game.h"
#include "petelib_plugin.h"

#if defined(PLIB_PLUGIN_STATIC_ENTRY)
const void *PLIB_PLUGIN_STATIC_ENTRY(void); /**< the game, compiled into this program */
#elif !defined(PLIB_GAME_MODULE_FILE)
#error Define PLIB_GAME_MODULE_FILE to the file name of the shared game library.
#endif

#define GAME_HOST_NAME "game host"
#define GAME_HOST_MAX_PATH 512
#define GAME_HOST_WAIT_SECONDS 0.02

static plib_plugin_registry_t registry;
static plib_game_config_t current; /**< what the window was last told */
static plib_messages_t *messages = NULL;
static plib_profiler_t *profiler = NULL;

static void host_log(const plib_log_level_t level, const char *const message)
{
    plib_core_get_api()->log(level, GAME_HOST_NAME, message);
}

static plib_result_t open_window(const plib_game_config_t *const config)
{
    if (config == NULL || config->struct_size < sizeof(*config) || (config->is_windowed && (config->width <= 0 || config->height <= 0)))
    {
        host_log(PLIB_LOG_ERROR, "open_window: struct_size, width or height is not set");
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (config->is_windowed)
    {
        if (!IsWindowReady())
        {
            SetConfigFlags(config->window_flags);
            InitWindow(config->width, config->height, config->title);

            if (!IsWindowReady())
            {
                host_log(PLIB_LOG_ERROR, "the window could not be opened");
                return PLIB_ERROR_PLATFORM;
            }
        }
        else
        {
            /* Only what the game changed: the player may have resized the window. */
            if (config->width != current.width || config->height != current.height)
            {
                SetWindowSize(config->width, config->height);
            }

            if (strcmp(config->title, current.title) != 0)
            {
                SetWindowTitle(config->title);
            }

            if (config->window_flags != current.window_flags)
            {
                host_log(PLIB_LOG_WARNING, "new window flags are used after a restart");
            }
        }

        SetTargetFPS(config->target_fps);
        SetExitKey(config->exit_key);
    }

    if (config->has_audio && !IsAudioDeviceReady())
    {
        InitAudioDevice(); /* a game can run without sound */
    }

    current = *config;
    return PLIB_OK;
}

static void close_window(void)
{
    if (IsAudioDeviceReady())
    {
        CloseAudioDevice();
    }

    if (IsWindowReady())
    {
        CloseWindow();
    }
}

/** @brief Makes what the host lends to every plugin.  A failure leaves NULL, which both modules accept. */
static void create_services(plib_game_host_t *const host)
{
    const plib_core_api_t *const core = plib_core_get_api();

    plib_messages_get_api()->create(core, NULL, &messages);

    if (host->is_development)
    {
        plib_profiler_get_api()->create(core, NULL, &profiler);
        plib_profiler_get_api()->set_thread_name(profiler, "main");
    }

    host->messages = messages;
    host->profiler = profiler;
}

static void destroy_services(void)
{
    plib_messages_get_api()->destroy(messages);
    plib_profiler_get_api()->destroy(profiler);

    messages = NULL;
    profiler = NULL;
}

/** @brief Runs frames until the game or the player quits.  @return The exit code. */
static int run_frames(const plib_plugin_t *const game)
{
    const plib_profiler_api_t *const marks = plib_profiler_get_api();

    while (!(IsWindowReady() && WindowShouldClose()))
    {
        if (plib_plugin_poll(&registry, NULL) > 0) /* logs its own errors */
        {
            host_log(PLIB_LOG_INFO, "running the new build");
        }

        const plib_game_api_t *const api = (const plib_game_api_t *)plib_plugin_find_api(&registry, PLIB_GAME_PLUGIN_NAME, PLIB_GAME_API_MAJOR, 0);

        if (api == NULL)
        {
            /* A build failed and the old one could not go on: wait for a good one. */
            if (IsWindowReady())
            {
                PollInputEvents();
            }

            WaitTime(GAME_HOST_WAIT_SECONDS);
            continue;
        }

        const float delta_seconds = IsWindowReady() ? GetFrameTime() : 0.0f;

        marks->begin(profiler, "messages");
        plib_messages_get_api()->deliver(messages);
        marks->end(profiler);

        marks->begin(profiler, "plugins");
        plib_plugin_update_all(&registry, delta_seconds);
        marks->end(profiler);

        marks->begin(profiler, "game");

        const bool is_running = api->frame(game->context.state, delta_seconds);

        marks->end(profiler);
        marks->next_frame(profiler);

        if (!is_running)
        {
            return (api->get_exit_code != NULL) ? (int)api->get_exit_code(game->context.state) : 0;
        }
    }

    return 0;
}

static plib_plugin_t *add_game(const char *const program_folder)
{
#if defined(PLIB_PLUGIN_STATIC_ENTRY)
    (void)program_folder;
    return plib_plugin_add_static_v2(&registry, (const plib_plugin_desc_v2_t *)PLIB_PLUGIN_STATIC_ENTRY());
#else
    char path[GAME_HOST_MAX_PATH * 2];

    snprintf(path, sizeof(path), "%s%s", program_folder, PLIB_GAME_MODULE_FILE);
    return plib_plugin_add_library(&registry, path, true);
#endif
}

int main(const int argc, char **const argv)
{
    char program_folder[GAME_HOST_MAX_PATH];
    char assets_folder[GAME_HOST_MAX_PATH + sizeof("assets")];
    plib_game_host_t host = {
        .struct_size = sizeof(host),
        .argument_count = argc,
        .arguments = argv,
        .open_window = open_window,
        .folder = program_folder,
        .assets_folder = assets_folder,
#if !defined(PETELIB_NO_HOT_RELOAD)
        .is_development = true,
#endif
    };
    int exit_code = 1;

    snprintf(program_folder, sizeof(program_folder), "%s", GetApplicationDirectory());

#if defined(PLIB_GAME_ASSETS_FOLDER)
    snprintf(assets_folder, sizeof(assets_folder), "%s", PLIB_GAME_ASSETS_FOLDER);
#else
    snprintf(assets_folder, sizeof(assets_folder), "%sassets", program_folder);
#endif

    memset(&current, 0, sizeof(current));
    create_services(&host);
    plib_plugin_registry_init(&registry, &host, NULL, 0);

    const plib_plugin_t *const game = plib_builtin_add_all(&registry) ? add_game(program_folder) : NULL;

    if (game == NULL)
    {
        host_log(PLIB_LOG_ERROR, plib_plugin_get_error(&registry));
    }
    else if (strcmp(game->name, PLIB_GAME_PLUGIN_NAME) != 0 || game->desc_v2 == NULL || game->desc_v2->api_major != PLIB_GAME_API_MAJOR || game->desc_v2->api_size < sizeof(plib_game_api_t))
    {
        host_log(PLIB_LOG_ERROR, "the library is not a game plugin for this version of petelib");
    }
    else if (!plib_plugin_start_all(&registry))
    {
        host_log(PLIB_LOG_ERROR, plib_plugin_get_error(&registry));
    }
    else
    {
        exit_code = run_frames(game);
    }

    /* The game stops while its window is still open. */
    plib_plugin_stop_all(&registry);
    destroy_services();
    close_window();
    plib_core_shutdown(); /* names whatever was not released */
    return exit_code;
}
