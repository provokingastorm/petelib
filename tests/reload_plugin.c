/**
 * @file reload_plugin.c
 * @brief The plugin library that test_reload.c swaps while it is running.
 *
 * CMake builds this file once per PLIB_RELOAD_VARIANT, so the test has a set
 * of real "rebuilds": good ones, and ones the registry has to refuse.
 */

#include "reload_plugin.h"

#define VARIANT_FIRST 1
#define VARIANT_SECOND 2
#define VARIANT_NEW_STATE_SIZE 3
#define VARIANT_LOWER_VERSION 4
#define VARIANT_RENAMED 5
#define VARIANT_WRONG_ABI 6
#define VARIANT_NO_ENTRY 7
#define VARIANT_FAILED_HOOK 8

#ifndef PLIB_RELOAD_VARIANT
#error Define PLIB_RELOAD_VARIANT to one of the VARIANT_ numbers above.
#endif

#if PLIB_RELOAD_VARIANT == VARIANT_NO_ENTRY

PLIB_PLUGIN_EXPORT int reload_plugin_unrelated_symbol(void);
PLIB_PLUGIN_EXPORT int reload_plugin_unrelated_symbol(void)
{
    return 0;
}

#else

static int get_build(void)
{
    return PLIB_RELOAD_VARIANT;
}

static int count_up(void *const state)
{
    reload_state_t *const counters = (reload_state_t *)state;

    counters->count += 1;
    return counters->count;
}

static const reload_api_t api = { get_build, count_up };

static bool on_load(const plib_plugin_context_t *const context)
{
    ((reload_state_t *)context->state)->loads += 1;
    return true;
}

static void on_unload(const plib_plugin_context_t *const context)
{
    *(int *)context->host += 1;
}

static bool on_reload(const plib_plugin_context_t *const context)
{
    ((reload_state_t *)context->state)->reloads += 1;
    return PLIB_RELOAD_VARIANT != VARIANT_FAILED_HOOK;
}

static const plib_plugin_desc_t descriptor = {
    .abi_version = (PLIB_RELOAD_VARIANT == VARIANT_WRONG_ABI) ? 99 : PLIB_PLUGIN_ABI_VERSION,
    .name = (PLIB_RELOAD_VARIANT == VARIANT_RENAMED) ? "someone_else" : "reload",
    .version = (PLIB_RELOAD_VARIANT == VARIANT_LOWER_VERSION) ? 1 : 2,
    .api = &api,
    .state_size = sizeof(reload_state_t) + (PLIB_RELOAD_VARIANT == VARIANT_NEW_STATE_SIZE),
    .load = on_load,
    .unload = on_unload,
    .reload = on_reload,
};

PLIB_PLUGIN_DEFINE_ENTRY(&descriptor)

#endif
