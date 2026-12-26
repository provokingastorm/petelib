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

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_DEVTOOLS_API_NAME "plib.devtools"
#define PLIB_DEVTOOLS_API_MAJOR 1
#define PLIB_DEVTOOLS_API_MINOR 0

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
    } plib_devtools_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_devtools_api_t *plib_devtools_get_api(void);

    /** @brief The developer tools as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_devtools_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_DEVTOOLS_API_H */
