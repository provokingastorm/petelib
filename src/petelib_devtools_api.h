/**
 * @file petelib_devtools_api.h
 * @brief The developer tools' function table and types, without raylib.
 *
 * Leave this plugin out of shipped builds.  Main thread only.
 */

#ifndef PETELIB_DEVTOOLS_API_H
#define PETELIB_DEVTOOLS_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_behavior_api.h"
#include "petelib_core.h"
#include "petelib_plugin.h"
#include "petelib_profiler_api.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_DEVTOOLS_API_NAME "plib.devtools"
#define PLIB_DEVTOOLS_API_MAJOR 1
#define PLIB_DEVTOOLS_API_MINOR 1

    typedef enum plib_devtools_mode_e
    {
        PLIB_DEVTOOLS_MODE_NONE = 0,
        PLIB_DEVTOOLS_MODE_VERIFY,
        PLIB_DEVTOOLS_MODE_CAPTURE
    } plib_devtools_mode_t;

    /** @brief Result of plib_devtools_parse_args. */
    typedef struct plib_devtools_args_s
    {
        plib_devtools_mode_t mode;
        int verify_target; /**< zero-based; -1 means all targets */
    } plib_devtools_args_t;

    /** @brief Where a tool draws, in pixels.  A field left at 0 means its default. */
    typedef struct plib_devtools_panel_s
    {
        uint32_t struct_size; /**< sizeof(plib_devtools_panel_t) */
        const char *title;    /**< for example the enemy's name; may be NULL */
        int32_t x;
        int32_t y;
        int32_t width;     /**< 0 for 320 */
        int32_t height;    /**< at most; 0 for down to the bottom of the window */
        int32_t font_size; /**< 0 for 10 */
    } plib_devtools_panel_t;

    typedef struct plib_devtools_api_s
    {
        uint32_t struct_size;
        /**
         * @brief Reads `--verify`, a target option of the game's own, and `--capture DIR`.
         *
         * `target_option` may be NULL.  `out_folder` receives DIR, or "".
         * @return PLIB_ERROR_CAPACITY when DIR does not fit.
         */
        plib_result_t (*parse_arguments)(int32_t argument_count, char *const *arguments, const char *target_option,
                                         char *out_folder, size_t folder_size, plib_devtools_args_t *out_arguments);
        /** @brief Saves RGBA pixels as folder/name.png. */
        plib_result_t (*save_png)(const unsigned char *rgba, int32_t width, int32_t height, const char *folder, const char *name);
        /** @brief Saves what is in the window as folder/name.png. */
        plib_result_t (*save_screenshot)(const char *folder, const char *name);
        /**
         * @brief Shows an actor's tree and what it is doing now, while a frame is being drawn.
         *
         * Green: active, with its seconds.  Yellow: it just ended.  White: it could start, if its
         * relevance test agrees.  Grey: it can't start; the reason stands behind it.  When there
         * are more nodes than lines, it shows the part around the active ones.  Since 1.1.
         */
        plib_result_t (*draw_behavior)(const plib_behavior_agent_t *actor, const plib_devtools_panel_t *panel);
        /** @brief Shows where the frame's time goes, the most expensive first.  Since 1.1. */
        plib_result_t (*draw_profile)(const plib_profiler_t *profiler, const plib_devtools_panel_t *panel);
    } plib_devtools_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_devtools_api_t *plib_devtools_get_api(void);

    /** @brief The developer tools as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_devtools_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_DEVTOOLS_API_H */
