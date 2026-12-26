/**
 * @file petelib_game.h
 * @brief The game as a plugin that petelib's game host runs and reloads.
 *
 * A game is an ordinary version 2 plugin (see petelib_plugin.h) called
 * #PLIB_GAME_PLUGIN_NAME.  Its state block is the whole game, its function
 * table is a plib_game_api_t, and its context's `host` is a plib_game_host_t.
 * petelib_add_game in CMake builds the program: with the game as a library that
 * reloads, or, with PETELIB_HOT_RELOAD off, as one program to ship.
 *
 * @code{.c}
 * static plib_result_t start(const plib_plugin_context_v2_t *context)
 * {
 *     const plib_game_host_t *host = (const plib_game_host_t *)context->host;
 *     const plib_game_config_t config = {
 *         .struct_size = sizeof(config), .is_windowed = true,
 *         .width = 1280, .height = 720, .target_fps = 60, .title = "My game",
 *     };
 *     const plib_result_t result = host->open_window(&config);
 *     return (result == PLIB_OK) ? game_init(context->state) : result;
 * }
 * @endcode
 *
 * @par Reloading
 * The window, the audio device and everything loaded into them stay, and so
 * does the state block.  Write `resume` to put back what the old code's memory
 * held: function pointers and string literals.  Raise `state_version` when the
 * state's layout changes, and add `migrate`, or restart the game.
 *
 * @par Other modules
 * The host starts petelib's own plugins first (see petelib_builtin.h), so
 * context->find_api reaches them.  They belong to the host and are not
 * reloaded with the game.
 *
 * @note Does not depend on raylib.  Main thread only.
 */

#ifndef PETELIB_GAME_H
#define PETELIB_GAME_H

#include <stdbool.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_messages_api.h"
#include "petelib_plugin.h"
#include "petelib_profiler_api.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_GAME_PLUGIN_NAME "game" /**< the name the host looks for */
#define PLIB_GAME_API_MAJOR 1
#define PLIB_GAME_API_MINOR 0
#define PLIB_GAME_MAX_TITLE 128

    /** @brief The window and devices a game wants.  Zero fields use the defaults. */
    typedef struct plib_game_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_game_config_t) */
        bool is_windowed;     /**< false for tests and servers */
        bool has_audio;       /**< open the audio device */
        int32_t width;
        int32_t height;
        int32_t target_fps;    /**< 0 for no limit */
        int32_t exit_key;      /**< raylib's KEY_*; 0 for none */
        uint32_t window_flags; /**< raylib's FLAG_*; only used when the window opens */
        char title[PLIB_GAME_MAX_TITLE];
    } plib_game_config_t;

    /** @brief What the host offers.  Reached through the plugin context's `host`. */
    typedef struct plib_game_host_s
    {
        uint32_t struct_size;
        int32_t argument_count; /**< as passed to main */
        char **arguments;
        /**
         * @brief Opens the window and audio device.  Call it from `start`.
         *
         * Calling it again, for example from `resume`, applies what changed in the size, title,
         * frame rate and exit key.  It never closes the window, because the game's textures live
         * in it.  The host closes it after `stop`.
         * @return PLIB_ERROR_PLATFORM if the window can't be opened.
         */
        plib_result_t (*open_window)(const plib_game_config_t *config);

        const char *folder;        /**< where the program is; ends with a slash */
        const char *assets_folder; /**< see petelib_add_game in CMakeLists.txt */
        bool is_development;       /**< false in a shipping build: don't watch files */
        plib_messages_t *messages; /**< between plugins; delivered before each frame */
        plib_profiler_t *profiler; /**< NULL in a shipping build, where marks do nothing */
    } plib_game_host_t;

    /** @brief The game's function table. */
    typedef struct plib_game_api_s
    {
        uint32_t struct_size;
        /**
         * @brief Runs one frame.
         * @param state The game's state block.
         * @param delta_seconds Last frame's duration; 0 without a window.
         * @return false to quit.
         */
        bool (*frame)(void *state, float delta_seconds);
        /** @brief The program's exit code, asked after `frame` returned false.  NULL means 0. */
        int32_t (*get_exit_code)(const void *state);
    } plib_game_api_t;

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_GAME_H */
