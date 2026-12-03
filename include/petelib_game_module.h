#ifndef PETELIB_GAME_MODULE_H
#define PETELIB_GAME_MODULE_H

#include <stdbool.h>
#include <stddef.h>

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PL_GAME_MODULE_API_VERSION 1
#define PL_GAME_MODULE_ENTRY_SYMBOL "pl_game_module_entry"
#define PL_GAME_MODULE_TITLE_MAX 128

    typedef struct pl_game_module_config_s
    {
        bool windowed;
        int width;
        int height;
        int target_fps;
        int exit_key;
        unsigned int window_flags;
        bool audio_device;
        char title[PL_GAME_MODULE_TITLE_MAX];
    }
    pl_game_module_config_t;

    typedef struct pl_game_module_api_s
    {
        int api_version;
        int state_version;
        size_t state_size;
        bool (*configure)(int argc, char **argv, void *state, pl_game_module_config_t *config);
        bool (*init)(void *state);
        bool (*frame)(void *state, float delta_seconds);
        void (*shutdown)(void *state);
        int (*exit_code)(const void *state);
    }
    pl_game_module_api_t;

#if defined(_WIN32)
#define PL_GAME_MODULE_EXPORT __declspec(dllexport)
#elif defined(__GNUC__)
#define PL_GAME_MODULE_EXPORT __attribute__((visibility("default")))
#else
#define PL_GAME_MODULE_EXPORT
#endif

#define PL_GAME_MODULE_DEFINE_ENTRY(api_pointer)                                                   \
    PL_GAME_MODULE_EXPORT const void *pl_game_module_entry(void);                                  \
    PL_GAME_MODULE_EXPORT const void *pl_game_module_entry(void)                                   \
    {                                                                                              \
        return (const void *)(api_pointer);                                                        \
    }

#ifdef __cplusplus
}
#endif
#endif
