/**
 * @file petelib_builtin.c
 * @brief Adds petelib's own modules to a plugin registry (see petelib_builtin.h).
 */

#include "petelib_builtin.h"

#include "petelib_archive_api.h"
#include "petelib_aseprite_api.h"
#include "petelib_assets_api.h"
#include "petelib_audio_api.h"
#include "petelib_behavior_api.h"
#include "petelib_console_api.h"
#include "petelib_crash_api.h"
#include "petelib_crowd_api.h"
#include "petelib_devtools_api.h"
#include "petelib_input_api.h"
#include "petelib_jobs_api.h"
#include "petelib_messages_api.h"
#include "petelib_navigation.h"
#include "petelib_net_api.h"
#include "petelib_profiler_api.h"
#include "petelib_replay_api.h"
#include "petelib_save_api.h"
#include "petelib_settings_api.h"
#include "petelib_synth_api.h"
#include "petelib_text_api.h"
#include "petelib_ui_api.h"

bool plib_builtin_add_all(plib_plugin_registry_t *const registry)
{
    const plib_plugin_desc_v2_t *const descriptors[] = {
        plib_navigation_get_plugin_desc_v2(),
        plib_behavior_get_plugin_desc(),
        plib_input_get_plugin_desc(),
        plib_console_get_plugin_desc(),
        plib_aseprite_get_plugin_desc(),
        plib_animation_get_plugin_desc(),
        plib_sprite_get_plugin_desc(),
        plib_synth_get_plugin_desc(),
        plib_net_get_plugin_desc(),
        plib_ui_get_plugin_desc(),
        plib_jobs_get_plugin_desc(),
        plib_save_get_plugin_desc(),
        plib_settings_get_plugin_desc(),
        plib_audio_get_plugin_desc(),
        plib_assets_get_plugin_desc(),
        plib_crash_get_plugin_desc(),
        plib_messages_get_plugin_desc(),
        plib_profiler_get_plugin_desc(),
        plib_crowd_get_plugin_desc(),
        plib_replay_get_plugin_desc(),
        plib_text_get_plugin_desc(),
        plib_archive_get_plugin_desc(),
#ifndef PETELIB_NO_DEVTOOLS
        plib_devtools_get_plugin_desc(),
#endif
    };

    for (size_t index = 0; index < sizeof(descriptors) / sizeof(descriptors[0]); ++index)
    {
        if (plib_plugin_add_static_v2(registry, descriptors[index]) == NULL)
        {
            return false;
        }
    }

    return true;
}
