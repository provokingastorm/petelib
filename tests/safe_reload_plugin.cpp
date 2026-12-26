/**
 * @file safe_reload_plugin.cpp
 * @brief The same plugin written in C++, to prove that the entry point keeps its name.
 */

#include <cstddef>

#include "safe_reload_plugin.h"

namespace
{

int get_build()
{
    return SAFE_CPP;
}

const safe_api_t api = { static_cast<uint32_t>(offsetof(safe_api_t, get_more)), get_build, nullptr };

const plib_plugin_desc_v2_t descriptor = {
    PLIB_PLUGIN_ABI_VERSION_2,
    static_cast<uint32_t>(sizeof(plib_plugin_desc_v2_t)),
    SAFE_PLUGIN_NAME,
    &api,
    static_cast<uint32_t>(offsetof(safe_api_t, get_more)),
    1,
    0,
    sizeof(safe_state_t),
    1,
    nullptr,
    0,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
};

} // namespace

PLIB_PLUGIN_DEFINE_ENTRY(&descriptor)
