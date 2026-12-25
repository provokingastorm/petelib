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

    typedef struct plib_game_module_api_s
    {
        int api_version;
        int state_version;
        size_t state_size;
        bool (*configure)(int argc, char **argv, void *state, plib_game_module_config_t *config);
        bool (*init)(void *state);
        bool (*frame)(void *state, float delta_seconds);
        void (*shutdown)(void *state);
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
