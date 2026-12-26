/**
 * @file petelib_internal.h
 * @brief Shared by petelib's own modules.  Not part of the public interface.
 */

#ifndef PETELIB_INTERNAL_H
#define PETELIB_INTERNAL_H

#include <string.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

/** @brief Logs a mistake in how a function was called.  @return PLIB_ERROR_INVALID_ARGUMENT. */
static inline plib_result_t plib_internal_bad_call(const plib_core_api_t *const core, const char *const module, const char *const message)
{
    if (core != NULL)
    {
        core->log(PLIB_LOG_ERROR, module, message);
    }

    return PLIB_ERROR_INVALID_ARGUMENT;
}

/** @brief Zeroed memory from the core.  NULL when there is none. */
static inline void *plib_internal_allocate(const plib_core_api_t *const core, const char *const module, const size_t size)
{
    void *const memory = core->allocate(size, 0, module);

    if (memory != NULL)
    {
        memset(memory, 0, size);
    }

    return memory;
}

/**
 * @brief Defines `plib_<module>_get_api` and `plib_<module>_get_plugin_desc` for a table.
 *
 * The plugins have no state: what they create belongs to whoever asked for it.
 */
#define PLIB_INTERNAL_DEFINE_PLUGIN(module, MODULE, table, needs, need_count) \
    const plib_##module##_api_t *plib_##module##_get_api(void)               \
    {                                                                        \
        return &(table);                                                     \
    }                                                                        \
                                                                             \
    const plib_plugin_desc_v2_t *plib_##module##_get_plugin_desc(void)       \
    {                                                                        \
        static const plib_plugin_desc_v2_t desc = {                          \
            .abi_version = PLIB_PLUGIN_ABI_VERSION_2,                        \
            .struct_size = sizeof(plib_plugin_desc_v2_t),                    \
            .name = PLIB_##MODULE##_API_NAME,                                \
            .api = &(table),                                                 \
            .api_size = sizeof(table),                                       \
            .api_major = PLIB_##MODULE##_API_MAJOR,                          \
            .api_minor = PLIB_##MODULE##_API_MINOR,                          \
            .state_version = 1,                                              \
            .requirements = (needs),                                         \
            .requirement_count = (need_count),                               \
        };                                                                   \
                                                                             \
        return &desc;                                                        \
    }

#endif /* PETELIB_INTERNAL_H */
