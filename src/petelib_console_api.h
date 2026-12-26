/**
 * @file petelib_console_api.h
 * @brief The in-game console as a function table.
 *
 * Commands belong to an owner.  A plugin registers its own in `start` and
 * `resume`, and removes them in `suspend` and `stop`.  Main thread only.
 */

#ifndef PETELIB_CONSOLE_API_H
#define PETELIB_CONSOLE_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#include "petelib_console.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_CONSOLE_API_NAME "plib.console"
#define PLIB_CONSOLE_API_MAJOR 1
#define PLIB_CONSOLE_API_MINOR 0

    typedef struct plib_console_api_s
    {
        uint32_t struct_size;
        plib_result_t (*create)(const plib_core_api_t *core, plib_console_t **out_console);
        void (*destroy)(plib_console_t *console);
        /**
         * @brief Adds a command, or replaces one of the same owner.
         * @return PLIB_ERROR_CAPACITY when the table is full, PLIB_ERROR_INVALID_ARGUMENT for a
         *     bad name or one that belongs to somebody else.
         */
        plib_result_t (*register_command)(plib_console_t *console, const char *owner, const char *name,
                                          plib_console_command_fn call, void *user);
        plib_result_t (*unregister_command)(plib_console_t *console, const char *name);
        int32_t (*unregister_owner)(plib_console_t *console, const char *owner); /**< how many were removed */
        /** @return PLIB_ERROR_NOT_FOUND when the line could not be run; the console shows why. */
        plib_result_t (*execute)(plib_console_t *console, const char *line);
        void (*print)(plib_console_t *console, const char *line);
        void (*set_open)(plib_console_t *console, bool is_open);
        bool (*is_open)(const plib_console_t *console);
        /** @brief Reads the keyboard.  @return true when the game should ignore it this frame. */
        bool (*update)(plib_console_t *console);
        void (*draw)(const plib_console_t *console);
    } plib_console_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_console_api_t *plib_console_get_api(void);

    /** @brief The console as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_console_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_CONSOLE_API_H */
