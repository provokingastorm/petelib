/**
 * @file hello.c
 * @brief The smallest game: a dot that follows the arrow keys.  docs/manual.md explains it.
 */

#include <string.h>

#include "raylib.h"
#include "petelib.h"

#define SPEED 200.0f

/** @brief Everything the game remembers.  It is kept when the code is reloaded. */
typedef struct hello_s
{
    plib_vec2_t position;
    int32_t frames_left; /**< for --check; -1 otherwise */
} hello_t;

static plib_result_t start(const plib_plugin_context_v2_t *const context)
{
    hello_t *const hello = (hello_t *)context->state;
    const plib_game_host_t *const host = (const plib_game_host_t *)context->host;
    const bool is_check = host->argument_count > 1 && strcmp(host->arguments[1], "--check") == 0;
    const plib_game_config_t config = { .struct_size = sizeof(config), .is_windowed = !is_check, .width = 640, .height = 360, .target_fps = 60, .exit_key = KEY_ESCAPE, .title = "Hello" };

    hello->position = (plib_vec2_t){ 320.0f, 180.0f };
    hello->frames_left = is_check ? 3 : -1;
    return host->open_window(&config);
}

static bool frame(void *const state, const float delta_seconds)
{
    hello_t *const hello = (hello_t *)state;

    if (hello->frames_left >= 0)
    {
        return hello->frames_left-- > 0; /* --check: no window, and over after a few frames */
    }

    hello->position.x += (float)(IsKeyDown(KEY_RIGHT) - IsKeyDown(KEY_LEFT)) * SPEED * delta_seconds;
    hello->position.y += (float)(IsKeyDown(KEY_DOWN) - IsKeyDown(KEY_UP)) * SPEED * delta_seconds;

    BeginDrawing();
    ClearBackground(RAYWHITE);
    DrawCircle((int)hello->position.x, (int)hello->position.y, 20.0f, MAROON);
    EndDrawing();

    return !WindowShouldClose();
}

static const plib_game_api_t game_api = { .struct_size = sizeof(game_api), .frame = frame };

static const plib_plugin_desc_v2_t descriptor = {
    .abi_version = PLIB_PLUGIN_ABI_VERSION_2,
    .struct_size = sizeof(descriptor),
    .name = PLIB_GAME_PLUGIN_NAME,
    .api_major = PLIB_GAME_API_MAJOR,
    .api_minor = PLIB_GAME_API_MINOR,
    .api = &game_api,
    .api_size = sizeof(game_api),
    .state_size = sizeof(hello_t),
    .state_version = 1, /* raise it when hello_t changes */
    .start = start,
};

PLIB_PLUGIN_DEFINE_ENTRY(&descriptor)
