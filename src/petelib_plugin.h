/**
 * @file petelib_plugin.h
 * @brief Plugins: game subsystems (AI, audio, a mission pack, ...) behind a
 * small descriptor, so the host can swap how a subsystem is built and loaded
 * without its callers noticing.
 *
 * A plugin is a plib_plugin_desc_t: a name, a version, the plugins it needs,
 * a pointer to its API (a table of function pointers the host defines), and
 * load / unload / reload hooks.  The same descriptor can come from:
 *
 * - the program itself: `plib_plugin_add_static(registry, my_plugin_desc())`
 * - a shared library: `plib_plugin_add_library(registry, "ai.dll", true)`.
 *   The library exports `const plib_plugin_desc_t *plib_plugin_entry(void)`
 *   (use #PLIB_PLUGIN_DEFINE_ENTRY).  It is loaded through petelib's hot
 *   reload module, so with hot reload on, rebuilding the library swaps the
 *   new code in while the game runs.
 *
 * @par Starting
 * plib_plugin_start_all orders plugins so that each starts after the ones it
 * requires, checks the required versions, and calls `load` on each.  Missing
 * or too old requirements, cycles and failed loads stop the whole start
 * (everything already started is unloaded again).
 *
 * @par Talking to the host and each other
 * Every hook gets a plib_plugin_context_t: the host's pointer (usually the
 * game), the host services table (functions the host lends to plugins that
 * live in a library and cannot link against the program), the plugin's state
 * block, and the registry, for plib_plugin_get_api.
 *
 * @par State and hot reload
 * A library's code, string literals and static data vanish when it is
 * reloaded.  So:
 * - State that must survive goes in host memory: either the host's own
 *   structs, or the plugin's state block (`state_size` zeroed bytes the
 *   registry allocates at start and frees at stop).
 * - Function pointers and string literals stored in host memory must be
 *   rebuilt by the `reload` hook, which runs on the new build.
 * - API pointers are refreshed in plib_plugin_s::api.  Don't cache one across
 *   frames; read it from the plugin (or plib_plugin_get_api) when calling.
 *
 * @par
 * A new build is rejected (the old one keeps running) if its ABI version,
 * name or state size differ, or if its version is lower.
 *
 * @note This module does not depend on raylib.
 */

#ifndef PETELIB_PLUGIN_H
#define PETELIB_PLUGIN_H

#include <stdbool.h>
#include <stddef.h>

#include "petelib_hot_reload.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_PLUGIN_ABI_VERSION 1 /**< layout of plib_plugin_desc_t */
#define PLIB_PLUGIN_MAX 16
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

/**
 * @brief Exports a descriptor as a library's entry point.
 *
 * @code{.c}
 * PLIB_PLUGIN_DEFINE_ENTRY(&my_descriptor)
 * @endcode
 * @param descriptor_pointer Pointer to the plugin's plib_plugin_desc_t.
 */
#define PLIB_PLUGIN_DEFINE_ENTRY(descriptor_pointer)                                                 \
    PLIB_PLUGIN_EXPORT const void *plib_plugin_entry(void);                                            \
    PLIB_PLUGIN_EXPORT const void *plib_plugin_entry(void)                                             \
    {                                                                                              \
        return (const void *)(descriptor_pointer);                                                 \
    }

    typedef struct plib_plugin_registry_s plib_plugin_registry_t;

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
        const plib_plugin_desc_t *desc;  /**< in the library for library plugins */
        const void *api;               /**< desc->api, refreshed on reload */
        plib_plugin_source_t source;
        plib_hot_module_t module; /**< library plugins only */
        bool hot_reload;
        bool is_started;
        int reload_count;
        plib_plugin_context_t context;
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
     * A rejected build or a failed reload hook sets the error.
     * @param registry Registry to poll.
     * @param[out] failures Receives the count of failures when it is not NULL.
     * @return How many plugins were reloaded.
     */
    int plib_plugin_poll(plib_plugin_registry_t *registry, int *failures);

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
     * @param registry Registry to search.
     * @param name Plugin name.
     * @param min_version Lowest acceptable version.
     * @return The plugin's API, or NULL.
     */
    const void *plib_plugin_get_api(const plib_plugin_registry_t *registry, const char *name,
                                  int min_version);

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
