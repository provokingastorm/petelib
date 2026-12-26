/**
 * @file petelib_settings_api.h
 * @brief Named values for menus, files and the console, as a function table.
 *
 * Add each setting once with its limits and default.  A settings file is text,
 * one `name = value` per line, so players can edit it.  Values that are not
 * right are logged and skipped.  Names that nobody has added yet are kept and
 * used when they are, and are never lost when the file is saved again.
 *
 * Main thread only.
 *
 * @par Reloading
 * Settings hold no pointers into your plugin.  Adding one again keeps its
 * value and takes the new limits, so call `add` in both `start` and `resume`.
 */

#ifndef PETELIB_SETTINGS_API_H
#define PETELIB_SETTINGS_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#include "petelib_console_api.h"
#include "petelib_jobs_api.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_SETTINGS_API_NAME "plib.settings"
#define PLIB_SETTINGS_API_MAJOR 1
#define PLIB_SETTINGS_API_MINOR 0

#define PLIB_SETTINGS_MAX 256
#define PLIB_SETTINGS_MAX_NAME 64   /**< letters, digits, '_', '-' and '.' */
#define PLIB_SETTINGS_MAX_TEXT 128  /**< longest value, with the closing zero */

    typedef enum plib_setting_type_e
    {
        PLIB_SETTING_BOOL = 0,
        PLIB_SETTING_INTEGER,
        PLIB_SETTING_FLOAT,
        PLIB_SETTING_TEXT
    } plib_setting_type_t;

    typedef struct plib_settings_s plib_settings_t;

    typedef struct plib_setting_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_setting_config_t) */
        const char *name;     /**< for example "audio.music_volume" */
        const char *description; /**< shown by the console; may be NULL */
        plib_setting_type_t type;
        double default_number; /**< for every type but text; bool: 0 or 1 */
        double minimum;
        double maximum;           /**< no limits when it equals `minimum` */
        const char *default_text; /**< for text; NULL for "" */
        bool is_temporary;        /**< never written to the file, for debugging */
    } plib_setting_config_t;

    typedef struct plib_settings_api_s
    {
        uint32_t struct_size;
        plib_result_t (*create)(const plib_core_api_t *core, plib_settings_t **out_settings);
        void (*destroy)(plib_settings_t *settings);
        /** @brief Adds a setting, or changes the limits of one with the same type. */
        plib_result_t (*add)(plib_settings_t *settings, const plib_setting_config_t *config);

        /** @brief Sets a number or bool, moved to within the limits. */
        plib_result_t (*set_number)(plib_settings_t *settings, const char *name, double value);
        /** @brief Sets any type from text: "on", "0.5", "Pete". */
        plib_result_t (*set_text)(plib_settings_t *settings, const char *name, const char *text);
        /** @brief Back to the default.  NULL for every setting. */
        plib_result_t (*reset)(plib_settings_t *settings, const char *name);

        double (*get_number)(const plib_settings_t *settings, const char *name); /**< 0 when missing */
        bool (*get_bool)(const plib_settings_t *settings, const char *name);     /**< false when missing */
        /** @brief Any type as text.  @return PLIB_ERROR_NOT_FOUND or PLIB_ERROR_CAPACITY. */
        plib_result_t (*get_text)(const plib_settings_t *settings, const char *name, char *out_text, size_t capacity);
        /** @brief Goes up when any value changes.  Compare it to notice changes cheaply. */
        uint32_t (*get_change_count)(const plib_settings_t *settings);

        int32_t (*get_count)(const plib_settings_t *settings);
        /** @brief Name of the setting at `index`, in the order they were added, or NULL. */
        const char *(*get_name)(const plib_settings_t *settings, int32_t index);

        /** @return PLIB_ERROR_NOT_FOUND when there is no file, as on the first start. */
        plib_result_t (*load)(plib_settings_t *settings, const char *path);
        /** @brief Writes the file.  A crash halfway leaves the old one. */
        plib_result_t (*save)(const plib_settings_t *settings, const char *path);

        /**
         * @brief Adds the console commands `get`, `set`, `reset` and `settings`.
         *
         * They belong to the owner "plib.settings".  Remove them with the console's
         * unregister_owner before you destroy the settings.
         */
        plib_result_t (*add_commands)(plib_settings_t *settings, const plib_console_api_t *console_api, plib_console_t *console);
        /**
         * @brief Like `save`, in a job, so that a slow disk does not hold up the game.
         *
         * Writes the values of this moment.  Before a `load`, call the pool's wait_for_owner with
         * "plib.settings".  A job that fails says so in the log.
         */
        plib_result_t (*save_in_background)(const plib_settings_t *settings, const char *path, const plib_jobs_api_t *jobs_api, plib_jobs_t *pool);
    } plib_settings_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_settings_api_t *plib_settings_get_api(void);

    /** @brief Settings as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_settings_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_SETTINGS_API_H */
