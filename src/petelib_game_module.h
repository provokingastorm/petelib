/**
 * @file petelib_game_module.h
 * @brief Common hot-reload game module interface.
 */

#ifndef PETELIB_GAME_MODULE_H
#define PETELIB_GAME_MODULE_H

#include <stdbool.h>
#include <stddef.h>

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_GAME_MODULE_API_VERSION 1
#define PLIB_GAME_MODULE_ENTRY_SYMBOL "plib_game_module_entry"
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
         * Runs before the window and audio device open, on every start including reloads.
         * @param argc Argument count, as passed to main.
         * @param argv Argument values, as passed to main.
         * @param state Zeroed block of `state_size` bytes.
         * @param[out] config Zeroed, except that `exit_key` is KEY_ESCAPE.
         * @return false to abort the start.
         */
        bool (*configure)(int argc, char **argv, void *state, plib_game_module_config_t *config);
        /**
         * @brief Starts the game, after the window and audio device were opened.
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

#if defined(_WIN32)
#define PLIB_GAME_MODULE_EXPORT __declspec(dllexport)
#elif defined(__GNUC__)
#define PLIB_GAME_MODULE_EXPORT __attribute__((visibility("default")))
#else
#define PLIB_GAME_MODULE_EXPORT
#endif

#define PLIB_GAME_MODULE_DEFINE_ENTRY(api_pointer)                                                   \
    PLIB_GAME_MODULE_EXPORT const void *plib_game_module_entry(void);                                  \
    PLIB_GAME_MODULE_EXPORT const void *plib_game_module_entry(void)                                   \
    {                                                                                              \
        return (const void *)(api_pointer);                                                        \
    }

#ifdef __cplusplus
}
#endif
#endif
