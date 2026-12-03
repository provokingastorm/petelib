/*
 * petelib_plugin.h
 * ----------------------------------------------------------------------------
 * Plugins: game subsystems (AI, audio, a mission pack, ...) behind a small
 * descriptor, so the host can swap how a subsystem is built and loaded
 * without its callers noticing.
 *
 * A plugin is a pl_plugin_desc_t: a name, a version, the plugins it needs,
 * a pointer to its API (a table of function pointers the host defines), and
 * load / unload / reload hooks.  The same descriptor can come from:
 *
 *   - the program itself:  pl_plugin_add_static(registry, my_plugin_desc())
 *   - a shared library:    pl_plugin_add_library(registry, "ai.dll", true)
 *     The library exports `const pl_plugin_desc_t *pl_plugin_entry(void)`
 *     (use PL_PLUGIN_DEFINE_ENTRY).  It is loaded through petelib's hot
 *     reload module, so with hot reload on, rebuilding the library swaps the
 *     new code in while the game runs.
 *
 * Starting
 *   pl_plugin_start_all orders plugins so that each starts after the ones
 *   it requires, checks the required versions, and calls `load` on each.
 *   Missing or too old requirements, cycles and failed loads stop the whole
 *   start (everything already started is unloaded again).
 *
 * Talking to the host and each other
 *   Every hook gets a pl_plugin_context_t: the host's pointer (usually the
 *   game), the host services table (functions the host lends to plugins
 *   that live in a library and cannot link against the program), the
 *   plugin's state block, and the registry, for pl_plugin_get_api.
 *
 * State and hot reload
 *   A library's code, string literals and static data vanish when it is
 *   reloaded.  So:
 *   - State that must survive goes in host memory: either the host's own
 *     structs, or the plugin's state block (`state_size` zeroed bytes the
 *     registry allocates at start and frees at stop).
 *   - Function pointers and string literals stored in host memory must be
 *     rebuilt by the `reload` hook, which runs on the new build.
 *   - API pointers are refreshed in pl_plugin_t::api.  Don't cache one
 *     across frames; read it from the plugin (or pl_plugin_get_api) when
 *     calling.
 *   A new build is rejected (the old one keeps running) if its ABI version,
 *   name or state size differ, or if its version is lower.
 *
 * This module does not depend on raylib.
 * ----------------------------------------------------------------------------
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

#define PL_PLUGIN_ABI_VERSION 1 /* layout of pl_plugin_desc_t     */
#define PL_PLUGIN_MAX 16
#define PL_PLUGIN_MAX_REQUIRES 8
#define PL_PLUGIN_MAX_NAME 32
#define PL_PLUGIN_ERROR_SIZE 256
#define PL_PLUGIN_ENTRY_SYMBOL "pl_plugin_entry"

#if defined(_WIN32)
#define PL_PLUGIN_EXPORT __declspec(dllexport)
#elif defined(__GNUC__)
#define PL_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define PL_PLUGIN_EXPORT
#endif

/* Exports a descriptor as a library's entry point:
 *     PL_PLUGIN_DEFINE_ENTRY(&my_descriptor) */
#define PL_PLUGIN_DEFINE_ENTRY(descriptor_pointer)                                                 \
    PL_PLUGIN_EXPORT const void *pl_plugin_entry(void);                                            \
    PL_PLUGIN_EXPORT const void *pl_plugin_entry(void)                                             \
    {                                                                                              \
        return (const void *)(descriptor_pointer);                                                 \
    }

    typedef struct pl_plugin_registry_s pl_plugin_registry_t;

    /* What every hook is given. */
    typedef struct pl_plugin_context_s
    {
        pl_plugin_registry_t *registry;
        void *host;                /* the host's pointer     */
        const void *host_services; /* may be NULL            */
        int host_services_version;
        void *state; /* NULL if state_size 0   */
        size_t state_size;
    }
    pl_plugin_context_t;

    /* "I need plugin `name`, at least `min_version`." */
    typedef struct pl_plugin_requirement_s
    {
        const char *name;
        int min_version;
    }
    pl_plugin_requirement_t;

    typedef struct pl_plugin_desc_s
    {
        int abi_version;   /* PL_PLUGIN_ABI_VERSION                  */
        const char *name;  /* unique; shorter than PL_PLUGIN_MAX_NAME */
        int version;       /* checked against requirements           */
        const void *api;   /* the plugin's function table            */
        size_t state_size; /* host owned bytes kept across reloads   */

        /* Plugins that must start first; the list ends at the first NULL name. */
        pl_plugin_requirement_t requirements[PL_PLUGIN_MAX_REQUIRES];

        /* All optional.  `load` runs at start (after the required plugins);
         * returning false fails the start.  `unload` runs at stop, in reverse
         * order.  `reload` runs on a new library build after it replaced the
         * old one; returning false is reported by pl_plugin_poll. */
        bool (*load)(const pl_plugin_context_t *context);
        void (*unload)(const pl_plugin_context_t *context);
        bool (*reload)(const pl_plugin_context_t *context);
    }
    pl_plugin_desc_t;

    typedef enum pl_plugin_source_e
    {
        PL_PLUGIN_SOURCE_STATIC = 0, /* compiled into the program             */
        PL_PLUGIN_SOURCE_LIBRARY     /* loaded from a shared library          */
    }
    pl_plugin_source_t;

    typedef struct pl_plugin_s
    {
        char name[PL_PLUGIN_MAX_NAME]; /* survives reloads */
        const pl_plugin_desc_t *desc;  /* in the library for library plugins */
        const void *api;               /* desc->api, refreshed on reload     */
        pl_plugin_source_t source;
        pl_hot_module_t module; /* library plugins only               */
        bool hot_reload;
        bool is_started;
        int reload_count;
        pl_plugin_context_t context;
    }
    pl_plugin_t;

    struct pl_plugin_registry_s
    {
        pl_plugin_t plugins[PL_PLUGIN_MAX];
        int plugin_count;
        int start_order[PL_PLUGIN_MAX]; /* plugin indices, load order  */
        int started_count;
        void *host;
        const void *host_services;
        int host_services_version;
        char error[PL_PLUGIN_ERROR_SIZE];
    }
    ;

    /* Empties the registry and records what every hook's context carries. */
    void pl_plugin_registry_init(pl_plugin_registry_t *registry, void *host,
                                 const void *host_services, int host_services_version);

    /* Adds a plugin compiled into the program.  NULL on error (bad descriptor,
     * duplicate name, registry full or already started). */
    pl_plugin_t *pl_plugin_add_static(pl_plugin_registry_t *registry, const pl_plugin_desc_t *desc);

    /* Loads a shared library that defines PL_PLUGIN_ENTRY_SYMBOL and adds its
     * plugin.  With `hot_reload`, pl_plugin_poll watches the file.  NULL on
     * error. */
    pl_plugin_t *pl_plugin_add_library(pl_plugin_registry_t *registry, const char *library_path,
                                       bool hot_reload);

    /* Orders the plugins by their requirements and loads them all.  False on
     * the first problem, with nothing left started. */
    bool pl_plugin_start_all(pl_plugin_registry_t *registry);

    /* Call once per frame.  Swaps in rebuilt hot reload libraries and runs
     * their reload hooks.  Returns how many plugins were reloaded; a rejected
     * build or a failed reload hook sets the error (and the count of failures
     * goes to `failures` when it is not NULL). */
    int pl_plugin_poll(pl_plugin_registry_t *registry, int *failures);

    /* Unloads every started plugin in reverse order, frees state blocks,
     * closes libraries and empties the registry. */
    void pl_plugin_stop_all(pl_plugin_registry_t *registry);

    /* By name; NULL if absent. */
    pl_plugin_t *pl_plugin_find(pl_plugin_registry_t *registry, const char *name);

    /* A started plugin's API if its version is at least `min_version`. */
    const void *pl_plugin_get_api(const pl_plugin_registry_t *registry, const char *name,
                                  int min_version);

    /* Last error, for logging.  Never NULL; "" when none. */
    const char *pl_plugin_get_error(const pl_plugin_registry_t *registry);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_PLUGIN_H */
