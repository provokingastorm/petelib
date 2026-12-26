/**
 * @file safe_reload_plugin.c
 * @brief The version 2 plugin that test_safe_reload.c swaps while it is running.
 */

#include <stddef.h>
#include <string.h>

#include "safe_reload_plugin.h"

#ifndef PLIB_RELOAD_VARIANT
#error Define PLIB_RELOAD_VARIANT to one of the SAFE_ numbers.
#endif

#define BUILD PLIB_RELOAD_VARIANT
#define HAS_NEW_STATE (BUILD == SAFE_NEW_LAYOUT || BUILD == SAFE_MIGRATES || BUILD == SAFE_MIGRATE_FAILS)

static int get_build(void)
{
    return BUILD;
}

static const safe_api_t api = {
    .struct_size = (BUILD == SAFE_MORE_FUNCTIONS) ? sizeof(safe_api_t) : offsetof(safe_api_t, get_more),
    .get_build = get_build,
    .get_more = get_build,
};

static void on_command(plib_console_t *const console, const int count, const char *const *const arguments, void *const user)
{
    (void)console;
    (void)count;
    (void)arguments;

    ((safe_host_t *)user)->command_calls = BUILD;
}

static plib_result_t add_commands(safe_host_t *const host)
{
    return host->register_owned(host->console, SAFE_PLUGIN_NAME, "safe_build", on_command, host) ? PLIB_OK : PLIB_ERROR_CAPACITY;
}

static plib_result_t on_start(const plib_plugin_context_v2_t *const context)
{
    safe_host_t *const host = (safe_host_t *)context->host;

    host->starts += 1;
    return add_commands(host);
}

static void on_stop(const plib_plugin_context_v2_t *const context)
{
    safe_host_t *const host = (safe_host_t *)context->host;

    host->stops += 1;
    host->unregister_owner(host->console, SAFE_PLUGIN_NAME);
}

static plib_result_t on_suspend(const plib_plugin_context_v2_t *const context)
{
    safe_host_t *const host = (safe_host_t *)context->host;

    if (host->busy_frames > 0)
    {
        host->busy_frames -= 1;
        return PLIB_ERROR_WOULD_BLOCK;
    }

    host->suspends += 1;
    host->unregister_owner(host->console, SAFE_PLUGIN_NAME);
    return PLIB_OK;
}

static plib_result_t on_resume(const plib_plugin_context_v2_t *const context)
{
    safe_host_t *const host = (safe_host_t *)context->host;

    host->resumes += 1;

    if (BUILD == SAFE_RESUME_FAILS)
    {
        memset(context->state, 0xEE, context->state_size);
        return PLIB_ERROR_PLATFORM;
    }

    return host->refuse_all ? PLIB_ERROR_PLATFORM : add_commands(host);
}

static plib_result_t on_migrate(const plib_plugin_context_v2_t *const context, const void *const old_state, const size_t old_size, const uint32_t old_version)
{
    const safe_state_t *const old = (const safe_state_t *)old_state;
    safe_state_v2_t *const state = (safe_state_v2_t *)context->state;

    if (old_version != 1 || old_size != sizeof(*old) || BUILD == SAFE_MIGRATE_FAILS)
    {
        return PLIB_ERROR_CORRUPT_DATA;
    }

    state->total = old->count;
    state->migrations += 1;
    return PLIB_OK;
}

static void on_update(const plib_plugin_context_v2_t *const context, const float delta_seconds)
{
    if (delta_seconds > 0.0f)
    {
        ((safe_host_t *)context->host)->updates += 1;
    }
}

static const plib_plugin_requirement_v2_t requirements[] = {
    { "not_there", 1, 0 },
};

static const plib_plugin_desc_v2_t descriptor = {
    .abi_version = PLIB_PLUGIN_ABI_VERSION_2,
    .struct_size = sizeof(plib_plugin_desc_v2_t),
    .name = SAFE_PLUGIN_NAME,
    .api = &api,
    .api_size = (BUILD == SAFE_MORE_FUNCTIONS) ? sizeof(safe_api_t) : offsetof(safe_api_t, get_more),
    .api_major = (BUILD == SAFE_NEW_MAJOR) ? 2 : 1,
    .api_minor = (BUILD == SAFE_MORE_FUNCTIONS) ? 1 : 0,
    .state_size = (BUILD == SAFE_MIGRATES || BUILD == SAFE_SILENT_SIZE) ? sizeof(safe_state_v2_t) : sizeof(safe_state_t),
    .state_version = HAS_NEW_STATE ? 2 : 1,
    .requirements = requirements,
    .requirement_count = (BUILD == SAFE_NEW_REQUIREMENT) ? 1 : 0,
    .start = on_start,
    .stop = on_stop,
    .suspend = on_suspend,
    .resume = on_resume,
    .migrate = (BUILD == SAFE_NEW_LAYOUT) ? NULL : on_migrate,
    .update = on_update,
};

PLIB_PLUGIN_DEFINE_ENTRY(&descriptor)
