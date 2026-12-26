/**
 * @file petelib_crash_api.h
 * @brief Crash reports, as a function table.
 *
 * After `install`, a crash writes a text file with the reason, where it
 * happened, the last lines of the log and your notes.  On Windows, a .dmp file
 * next to it opens in Visual Studio.  Nothing is sent anywhere: ask the player
 * first, because reports can hold names, paths and other private data.
 *
 * Keep the .pdb files (or the unstripped program) of each version you ship.
 * The addresses in a report mean nothing without them.
 *
 * One set of handlers for the whole program.  Main thread only, but crashes on
 * every thread are caught.
 */

#ifndef PETELIB_CRASH_API_H
#define PETELIB_CRASH_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_CRASH_API_NAME "plib.crash"
#define PLIB_CRASH_API_MAJOR 1
#define PLIB_CRASH_API_MINOR 0

    typedef struct plib_crash_config_s
    {
        uint32_t struct_size;    /**< sizeof(plib_crash_config_t) */
        const char *folder;      /**< where reports go; created if needed */
        const char *application; /**< the game's name */
        const char *version;     /**< the game's version */
    } plib_crash_config_t;

    typedef struct plib_crash_api_s
    {
        uint32_t struct_size;
        plib_result_t (*install)(const plib_core_api_t *core, const plib_crash_config_t *config);
        /** @brief Puts back the handlers that were there before. */
        void (*uninstall)(void);
        /** @brief One line about what the game is doing, for the report.  Replaces the last one. */
        void (*set_note)(const char *note);
        /** @brief Writes a report now, for an error you noticed yourself.  `out_path` may be NULL. */
        plib_result_t (*write_report)(const char *reason, char *out_path, size_t capacity);
    } plib_crash_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_crash_api_t *plib_crash_get_api(void);

    /** @brief Crash reports as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_crash_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_CRASH_API_H */
