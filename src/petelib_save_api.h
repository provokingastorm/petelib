/**
 * @file petelib_save_api.h
 * @brief Save files that survive crashes, as a function table.
 *
 * A save file holds a block of bytes with a version and a checksum.  `write`
 * finishes a new file before it touches the old one, and keeps the old one as
 * a backup.  `read` checks the bytes, and falls back on the backup when the
 * newest file is damaged or missing.
 *
 * What the bytes mean is up to the game.  Use the version to read older saves.
 * Paths are UTF-8.  Any thread, one at a time for each path, so a job can save.
 *
 * The checksum finds damage, not cheating: a player can edit a save.  So check
 * every value you read.
 */

#ifndef PETELIB_SAVE_API_H
#define PETELIB_SAVE_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_jobs_api.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_SAVE_API_NAME "plib.save"
#define PLIB_SAVE_API_MAJOR 1
#define PLIB_SAVE_API_MINOR 0

#define PLIB_SAVE_MAX_KIND 16                  /**< with the closing zero */
#define PLIB_SAVE_MAX_BYTES (256 * 1024 * 1024) /**< largest save */

    typedef struct plib_save_write_s
    {
        uint32_t struct_size; /**< sizeof(plib_save_write_t) */
        const char *path;
        const char *kind; /**< for example "my_game"; `read` refuses other kinds */
        uint32_t version; /**< of your data's layout */
        const void *data;
        size_t size;
    } plib_save_write_t;

    typedef struct plib_save_data_s
    {
        uint32_t struct_size; /**< set it to sizeof(plib_save_data_t) before the call */
        uint32_t version;
        void *data; /**< give it back with `release` */
        size_t size;
        bool is_recovered; /**< the newest file was damaged or missing: this one may be older */
    } plib_save_data_t;

    typedef struct plib_save_api_s
    {
        uint32_t struct_size;
        /**
         * @brief Finds the folder for a game's saves, and creates it.
         *
         * `%APPDATA%\name` on Windows, ~/Library/Application Support/name on macOS and
         * ~/.local/share/name on Linux.
         */
        plib_result_t (*get_folder)(const char *application, char *out_path, size_t capacity);
        /** @return PLIB_ERROR_PLATFORM when it can't be written.  The old save is still there. */
        plib_result_t (*write)(const plib_core_api_t *core, const plib_save_write_t *save);
        /**
         * @return PLIB_ERROR_NOT_FOUND when there is no save, PLIB_ERROR_CORRUPT_DATA when there is
         *     one but neither it nor the backup is intact.
         */
        plib_result_t (*read)(const plib_core_api_t *core, const char *path, const char *kind, plib_save_data_t *out_save);
        /** @brief Frees what `read` returned. */
        void (*release)(const plib_core_api_t *core, plib_save_data_t *save);
        /** @brief Deletes a save and its backup. */
        plib_result_t (*remove)(const char *path);
        /**
         * @brief Like `write`, in a job: use this while the game runs.
         *
         * Writing a file can take a tenth of a second, long enough to drop frames and key presses.
         * The data is copied, so it may change at once.  Saves are written in order: a second one
         * waits for the first.  Call it from one thread.  Before you `read` or `remove`, call the
         * pool's wait_for_owner with "plib.save".  A job that fails says so in the log.
         */
        plib_result_t (*write_in_background)(const plib_core_api_t *core, const plib_save_write_t *save, const plib_jobs_api_t *jobs_api, plib_jobs_t *pool);
    } plib_save_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_save_api_t *plib_save_get_api(void);

    /** @brief Save files as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_save_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_SAVE_API_H */
