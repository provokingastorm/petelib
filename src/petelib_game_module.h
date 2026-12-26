/**
 * @file petelib_game_module.h
 * @brief The older game module interface.  New games use petelib_game.h.
 *
 * Still supported: #PLIB_GAME_MODULE_DEFINE_ENTRY wraps such a module as a game
 * plugin, so the host only knows plugins.  A module like this starts over on
 * every reload, because its `init` always begins a new game, but the window
 * stays open.  To keep the game going across a reload, move to petelib_game.h.
 */

#ifndef PETELIB_GAME_MODULE_H
#define PETELIB_GAME_MODULE_H

#include <stdbool.h>
#include <stddef.h>

#include "petelib_plugin.h"
#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_GAME_MODULE_API_VERSION 1
#define PLIB_GAME_MODULE_TITLE_MAX 128

    typedef struct plib_game_module_config_s
    {
        bool windowed;
        int width;
        int height;
        int target_fps;
        int exit_key;
        unsigned int window_flags;
        bool audio_device;
        char title[PLIB_GAME_MODULE_TITLE_MAX];
    } plib_game_module_config_t;

    /** @brief Function table a game module gives its host. */
    typedef struct plib_game_module_api_s
    {
        int api_version;
        int state_version;
        size_t state_size;
        /**
         * @brief Reads the command line and fills in the host's configuration.
         *
         * Runs before the window and audio device open, and again on every reload.
         * @param argc Argument count, as passed to main.
         * @param argv Argument values, as passed to main.
         * @param state Zeroed block of `state_size` bytes.
         * @param[out] config Zeroed, except that `exit_key` is KEY_ESCAPE.
         * @return false to abort the start.
         */
        bool (*configure)(int argc, char **argv, void *state, plib_game_module_config_t *config);
        /**
         * @brief Starts the game, with the window and audio device open.
         * @param state The game's state block.
         * @return false to abort the start; `shutdown` is then not called.
         */
        bool (*init)(void *state);
        /**
         * @brief Runs one frame.
         * @param state The game's state block.
         * @param delta_seconds Last frame's duration in seconds; 0 when not windowed.
         * @return false to quit.
         */
        bool (*frame)(void *state, float delta_seconds);
        /**
         * @brief Releases what the game holds.  Called at exit and before a reload, while the
         * window is still open.
         * @param state The game's state block.
         */
        void (*shutdown)(void *state);
        /**
         * @brief The process exit code.  Called, before `shutdown`, only when `frame` returns
         * false.
         * @param state The game's state block.
         * @return The exit code.
         */
        int (*exit_code)(const void *state);
    } plib_game_module_api_t;

    /**
     * @brief Wraps a game module as the game plugin.  Used by #PLIB_GAME_MODULE_DEFINE_ENTRY.
     * @param api The module.  Must stay valid; one per library.
     * @return The descriptor, or NULL when the module is incomplete.
     */
    const plib_plugin_desc_v2_t *plib_game_module_get_plugin_desc(const plib_game_module_api_t *api);

#define PLIB_GAME_MODULE_EXPORT PLIB_PLUGIN_EXPORT

/** @brief Makes a library a game module.  Put it once in one file, outside of functions. */
#define PLIB_GAME_MODULE_DEFINE_ENTRY(api_pointer) PLIB_PLUGIN_DEFINE_ENTRY(plib_game_module_get_plugin_desc(api_pointer))

#ifdef __cplusplus
}
#endif
#endif
