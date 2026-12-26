/**
 * @file petelib_plugin.h
 * @brief Plugins: game subsystems (AI, audio, a mission pack, ...) behind a
 * small descriptor, so the host can swap how a subsystem is built and loaded
 * without its callers noticing.
 *
 * A plugin is described by a plib_plugin_desc_v2_t: a name, versions, the
 * plugins it needs, a function table, and hooks.  The same descriptor can come
 * from:
 *
 * - the program itself: plib_plugin_add_static_v2
 * - a shared library: plib_plugin_add_library(registry, "ai.dll", true).  The
 *   library names its descriptor with #PLIB_PLUGIN_DEFINE_ENTRY, in C or C++.
 *   With hot reload on, rebuilding it swaps the new code in while the game runs.
 *
 * @par Starting
 * plib_plugin_start_all orders plugins so that each starts after the ones it
 * requires, checks the required versions, and calls `start` on each.  The first
 * problem stops the whole start, and what was already started is stopped again.
 *
 * @par Function tables
 * The registry copies each table (a struct that begins with a uint32_t
 * `struct_size`, followed only by function pointers) to an address that never
 * changes, and overwrites the copy on a reload.  So look a table up once and
 * keep it: context->find_api in a plugin, plib_plugin_find_api in the host.
 *
 * @par Reloading
 * -# The new build is loaded beside the old one and checked: name, versions,
 *    requirements, function table and state version.
 * -# `suspend` on the old code: join threads, remove callbacks and commands.
 * -# The state block is saved.  If `state_version` changed, `migrate` on the new
 *    code fills a new block from the old one.
 * -# `resume` on the new code: put callbacks and commands back.
 * -# If a step fails, the saved state goes back, the old code is resumed and
 *    the new build is unloaded.  plib_plugin_poll reports it.
 *
 * @par Rules for a plugin that reloads
 * - A library's code, string literals and static data vanish with it.  Keep
 *   what matters in the state block or in memory from context->core, without
 *   function pointers or string literals in it.
 * - Raise `state_version` when the layout of anything kept that way changes.
 * - Only the state block is saved.  `resume` and `migrate` must do whatever can
 *   fail before they change separately allocated objects.
 * - The context is only valid during the call.  `core` and function tables may
 *   be kept.
 *
 * @par Version 1
 * plib_plugin_desc_t still works, in the same registry.  It has no state
 * version, so a changed layout of the same size goes unnoticed, and no
 * `suspend`.  A failed `reload` is undone: the state goes back, and `reload`
 * runs once more on the old build.  Its API is not copied, so don't keep the
 * pointer across frames.
 *
 * @par Threads
 * Main thread only, and never from inside a plugin's hook or function.
 *
 * @note This module does not depend on raylib.
 */

#ifndef PETELIB_PLUGIN_H
#define PETELIB_PLUGIN_H

#include <stdbool.h>
#include <stddef.h>

#include "petelib_core.h"
#include "petelib_hot_reload.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_PLUGIN_ABI_VERSION 1    /**< layout of plib_plugin_desc_t */
#define PLIB_PLUGIN_ABI_VERSION_2 2  /**< layout of plib_plugin_desc_v2_t */
#define PLIB_PLUGIN_MAX 32
#define PLIB_PLUGIN_MAX_REQUIRES 8
#define PLIB_PLUGIN_MAX_NAME 32
#define PLIB_PLUGIN_ERROR_SIZE 256
#define PLIB_PLUGIN_ENTRY_SYMBOL "plib_plugin_entry" /**< a library's entry point */

#if defined(_WIN32)
#define PLIB_PLUGIN_EXPORT __declspec(dllexport)
#elif defined(__GNUC__)
#define PLIB_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define PLIB_PLUGIN_EXPORT
#endif

#ifdef __cplusplus
#define PLIB_PLUGIN_C_LINKAGE extern "C" /**< keeps C++ from changing the exported name */
#else
#define PLIB_PLUGIN_C_LINKAGE
#endif

/**
 * @def PLIB_PLUGIN_DEFINE_ENTRY
 * @brief Exports a descriptor as a library's entry point.
 *
 * @code{.c}
 * PLIB_PLUGIN_DEFINE_ENTRY(&my_descriptor)
 * @endcode
 *
 * To compile the same source into the program instead, define
 * PLIB_PLUGIN_STATIC_ENTRY as a function name of its own for each plugin.  The
 * macro then defines `const void *that_name(void)`, for plib_plugin_add_static_v2.
 * @param descriptor_pointer Pointer to the plugin's plib_plugin_desc_v2_t or plib_plugin_desc_t.
 */
#if defined(PLIB_PLUGIN_STATIC_ENTRY)
#define PLIB_PLUGIN_DEFINE_ENTRY(descriptor_pointer)                    \
    PLIB_PLUGIN_C_LINKAGE const void *PLIB_PLUGIN_STATIC_ENTRY(void);   \
    PLIB_PLUGIN_C_LINKAGE const void *PLIB_PLUGIN_STATIC_ENTRY(void)    \
    {                                                                   \
        return (const void *)(descriptor_pointer);                      \
    }
#else
#define PLIB_PLUGIN_DEFINE_ENTRY(descriptor_pointer)                              \
    PLIB_PLUGIN_C_LINKAGE PLIB_PLUGIN_EXPORT const void *plib_plugin_entry(void); \
    PLIB_PLUGIN_C_LINKAGE PLIB_PLUGIN_EXPORT const void *plib_plugin_entry(void)  \
    {                                                                             \
        return (const void *)(descriptor_pointer);                                \
    }
#endif

    typedef struct plib_plugin_registry_s plib_plugin_registry_t;

    /* ====================================================================== */
    /* Version 2                                                              */
    /* ====================================================================== */

    /** @brief What every hook is given.  Valid only during the call. */
    typedef struct plib_plugin_context_v2_s
    {
        uint32_t struct_size;
        const plib_core_api_t *core; /**< the host's core; may be kept */
        plib_plugin_registry_t *registry;
        void *host;                /**< the host's pointer */
        const void *host_services; /**< may be NULL */
        int32_t host_services_version;
        void *state; /**< NULL if state_size 0 */
        size_t state_size;
        /**
         * @brief Finds another plugin's function table, or one published in the core.
         *
         * The table may be kept.  List the plugin as a requirement, so that it is there first.
         * @return The table, or NULL.
         */
        const void *(*find_api)(const struct plib_plugin_context_v2_s *context, const char *name,
                                uint16_t major, uint16_t minor);
    } plib_plugin_context_v2_t;

    /** @brief "I need plugin `name`, interface `major`, at least `minor`." */
    typedef struct plib_plugin_requirement_v2_s
    {
        const char *name;
        uint16_t major; /**< must match exactly; for a version 1 plugin, its version */
        uint16_t minor; /**< lowest acceptable */
    } plib_plugin_requirement_v2_t;

    /** @brief Describes a plugin.  Every hook is optional. */
    typedef struct plib_plugin_desc_v2_s
    {
        uint32_t abi_version; /**< PLIB_PLUGIN_ABI_VERSION_2 */
        uint32_t struct_size; /**< sizeof(plib_plugin_desc_v2_t) */
        const char *name;     /**< unique; shorter than PLIB_PLUGIN_MAX_NAME */

        const void *api;    /**< function table that begins with its uint32_t struct_size; may be NULL */
        uint32_t api_size;  /**< the same number */
        uint16_t api_major; /**< raise when callers must change; needs a restart */
        uint16_t api_minor; /**< raise when functions are added at the end */

        size_t state_size;      /**< zeroed bytes in the host that are kept across reloads */
        uint32_t state_version; /**< raise when the layout of anything kept changes */

        const plib_plugin_requirement_v2_t *requirements; /**< plugins that must start first */
        uint32_t requirement_count;

        /** @brief Runs at start, after the required plugins. */
        plib_result_t (*start)(const plib_plugin_context_v2_t *context);
        /** @brief Runs at stop, in reverse order.  Can come after `suspend` if no build could resume. */
        void (*stop)(const plib_plugin_context_v2_t *context);
        /**
         * @brief Old code, before a reload: join threads, remove callbacks.
         *
         * On failure it must leave the plugin running.  PLIB_ERROR_WOULD_BLOCK asks to be tried
         * again next frame; anything else refuses the new build.
         */
        plib_result_t (*suspend)(const plib_plugin_context_v2_t *context);
        /** @brief The code that goes on running after a reload, new or old: put them back. */
        plib_result_t (*resume)(const plib_plugin_context_v2_t *context);
        /**
         * @brief New code, when `state_version` changed: fills context->state (zeroed) from the
         * old block.  Without this hook such a build needs a restart.
         */
        plib_result_t (*migrate)(const plib_plugin_context_v2_t *context, const void *old_state,
                                 size_t old_size, uint32_t old_version);
        /** @brief Runs from plib_plugin_update_all. */
        void (*update)(const plib_plugin_context_v2_t *context, float delta_seconds);
    } plib_plugin_desc_v2_t;

    /* ====================================================================== */
    /* Version 1                                                              */
    /* ====================================================================== */

    /** @brief What every hook is given. */
    typedef struct plib_plugin_context_s
    {
        plib_plugin_registry_t *registry;
        void *host;                /**< the host's pointer */
        const void *host_services; /**< may be NULL */
        int host_services_version;
        void *state; /**< NULL if state_size 0 */
        size_t state_size;
    } plib_plugin_context_t;

    /** @brief "I need plugin `name`, at least `min_version`." */
    typedef struct plib_plugin_requirement_s
    {
        const char *name;
        int min_version;
    } plib_plugin_requirement_t;

    /** @brief Describes a plugin. */
    typedef struct plib_plugin_desc_s
    {
        int abi_version;   /**< PLIB_PLUGIN_ABI_VERSION */
        const char *name;  /**< unique; shorter than PLIB_PLUGIN_MAX_NAME */
        int version;       /**< checked against requirements */
        const void *api;   /**< the plugin's function table */
        size_t state_size; /**< host owned bytes kept across reloads */

        /** @brief Plugins that must start first; the list ends at the first NULL name. */
        plib_plugin_requirement_t requirements[PLIB_PLUGIN_MAX_REQUIRES];

        /**
         * @brief Optional.  Runs at start (after the required plugins); returning false fails the
         * start.
         */
        bool (*load)(const plib_plugin_context_t *context);
        /** @brief Optional.  Runs at stop, in reverse order. */
        void (*unload)(const plib_plugin_context_t *context);
        /**
         * @brief Optional.  Runs on a new library build after it replaced the old one; returning
         * false is reported by plib_plugin_poll.
         */
        bool (*reload)(const plib_plugin_context_t *context);
    } plib_plugin_desc_t;

    /* ====================================================================== */
    /* The registry                                                           */
    /* ====================================================================== */

    /** @brief Where a plugin comes from. */
    typedef enum plib_plugin_source_e
    {
        PLIB_PLUGIN_SOURCE_STATIC = 0, /**< compiled into the program */
        PLIB_PLUGIN_SOURCE_LIBRARY     /**< loaded from a shared library */
    } plib_plugin_source_t;

    /** @brief A plugin added to a registry. */
    typedef struct plib_plugin_s
    {
        char name[PLIB_PLUGIN_MAX_NAME]; /**< survives reloads */
        const plib_plugin_desc_t *desc;  /**< in the library for library plugins; NULL for version 2 */
        const plib_plugin_desc_v2_t *desc_v2; /**< NULL for version 1 */
        const void *api; /**< version 1: desc->api, refreshed on reload; version 2: `table` */
        plib_plugin_source_t source;
        plib_hot_module_t module; /**< library plugins only */
        bool hot_reload;
        bool is_started;
        int reload_count;
        plib_plugin_context_t context; /**< also holds the state of version 2 plugins */

        void *table;           /**< the function table at its lasting address */
        size_t table_capacity; /**< room in it for functions added later */
        bool is_published;     /**< its table is also in the core's list */
        bool is_suspended;     /**< a reload failed and the old code could not resume */
    } plib_plugin_t;

    /** @brief The added plugins and what every hook's context carries. */
    struct plib_plugin_registry_s
    {
        plib_plugin_t plugins[PLIB_PLUGIN_MAX];
        int plugin_count;
        int start_order[PLIB_PLUGIN_MAX]; /**< plugin indices, load order */
        int started_count;
        void *host;
        const void *host_services;
        int host_services_version;
        char error[PLIB_PLUGIN_ERROR_SIZE];
    };

    /**
     * @brief Empties the registry and records what every hook's context carries.
     * @param[out] registry Registry to initialize.
     * @param host The host's pointer.
     * @param host_services The host services table.  May be NULL.
     * @param host_services_version Version of the host services table.
     */
    void plib_plugin_registry_init(plib_plugin_registry_t *registry, void *host,
                                 const void *host_services, int host_services_version);

    /**
     * @brief Adds a plugin compiled into the program.
     * @param registry Registry to add to.
     * @param desc The plugin's descriptor.
     * @return The plugin, or NULL on error (bad descriptor, duplicate name, registry full or
     *     already started).
     */
    plib_plugin_t *plib_plugin_add_static(plib_plugin_registry_t *registry, const plib_plugin_desc_t *desc);

    /**
     * @brief Adds a version 2 plugin compiled into the program.
     * @param registry Registry to add to.
     * @param desc The plugin's descriptor.
     * @return The plugin, or NULL on error, as for plib_plugin_add_static.
     */
    plib_plugin_t *plib_plugin_add_static_v2(plib_plugin_registry_t *registry, const plib_plugin_desc_v2_t *desc);

    /**
     * @brief Loads a shared library that defines #PLIB_PLUGIN_ENTRY_SYMBOL and adds its plugin.
     * @param registry Registry to add to.
     * @param library_path Path of the shared library.
     * @param hot_reload If true, plib_plugin_poll watches the file.
     * @return The plugin, or NULL on error.
     */
    plib_plugin_t *plib_plugin_add_library(plib_plugin_registry_t *registry, const char *library_path,
                                       bool hot_reload);

    /**
     * @brief Orders the plugins by their requirements and loads them all.
     * @param registry Registry to start.
     * @return false on the first problem, with nothing left started.
     */
    bool plib_plugin_start_all(plib_plugin_registry_t *registry);

    /**
     * @brief Swaps in rebuilt hot reload libraries and runs their reload hooks.  Call once per
     * frame.
     *
     * A build that is broken, refused or fails while it is swapped in leaves the old one running,
     * is counted once in `failures`, sets the error and is logged.
     * @param registry Registry to poll.
     * @param[out] failures Receives the count of failures when it is not NULL.
     * @return How many plugins were reloaded.
     */
    int plib_plugin_poll(plib_plugin_registry_t *registry, int *failures);

    /**
     * @brief Reloads one library plugin now, even if its file has not changed.
     *
     * For a "reload" key, and for testing a plugin by reloading it again and again.
     * @param registry Registry to use.
     * @param name Plugin name.
     * @return true if the build was swapped in; otherwise the error is set.
     */
    bool plib_plugin_reload(plib_plugin_registry_t *registry, const char *name);

    /**
     * @brief Calls `update` on every version 2 plugin that has it, in start order.
     * @param registry Registry to update.
     * @param delta_seconds Time step in seconds.
     */
    void plib_plugin_update_all(plib_plugin_registry_t *registry, float delta_seconds);

    /**
     * @brief Unloads every started plugin in reverse order, frees state blocks, closes libraries
     * and empties the registry.
     * @param registry Registry to stop.
     */
    void plib_plugin_stop_all(plib_plugin_registry_t *registry);

    /**
     * @brief Finds a plugin by name.
     * @param registry Registry to search.
     * @param name Plugin name.
     * @return The plugin; NULL if absent.
     */
    plib_plugin_t *plib_plugin_find(plib_plugin_registry_t *registry, const char *name);

    /**
     * @brief A started plugin's API if its version is at least `min_version`.
     *
     * The version of a version 2 plugin is its `api_major`; use plib_plugin_find_api for those.
     * @param registry Registry to search.
     * @param name Plugin name.
     * @param min_version Lowest acceptable version.
     * @return The plugin's API, or NULL.
     */
    const void *plib_plugin_get_api(const plib_plugin_registry_t *registry, const char *name,
                                  int min_version);

    /**
     * @brief A started version 2 plugin's function table.
     *
     * The address stays the same until the plugin stops, reloads included.
     * @param registry Registry to search.
     * @param name Plugin name.
     * @param major Interface version, matched exactly.
     * @param minor Lowest acceptable minor version.
     * @return The table, or NULL.
     */
    const void *plib_plugin_find_api(const plib_plugin_registry_t *registry, const char *name, uint16_t major, uint16_t minor);

    /**
     * @brief Last error, for logging.
     * @param registry Registry to query.
     * @return The error text.  Never NULL; "" when none.
     */
    const char *plib_plugin_get_error(const plib_plugin_registry_t *registry);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_PLUGIN_H */
