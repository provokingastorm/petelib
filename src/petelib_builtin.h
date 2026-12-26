/**
 * @file petelib_builtin.h
 * @brief Adds petelib's own modules to a plugin registry.
 *
 * They are compiled in, so they are never reloaded, and what they create stays
 * valid when the plugin that asked for it is.  The game host does this for you.
 *
 * | Plugin | Header |
 * |---|---|
 * | plib.navigation | petelib_navigation.h |
 * | plib.behavior | petelib_behavior_api.h |
 * | plib.input | petelib_input_api.h |
 * | plib.console | petelib_console_api.h |
 * | plib.aseprite, plib.animation, plib.sprite | petelib_aseprite_api.h |
 * | plib.synth | petelib_synth_api.h |
 * | plib.net | petelib_net_api.h |
 * | plib.ui | petelib_ui_api.h |
 * | plib.jobs | petelib_jobs_api.h |
 * | plib.save | petelib_save_api.h |
 * | plib.settings | petelib_settings_api.h |
 * | plib.audio | petelib_audio_api.h |
 * | plib.assets | petelib_assets_api.h |
 * | plib.crash | petelib_crash_api.h |
 * | plib.messages | petelib_messages_api.h |
 * | plib.profiler | petelib_profiler_api.h |
 * | plib.devtools | petelib_devtools_api.h |
 */

#ifndef PETELIB_BUILTIN_H
#define PETELIB_BUILTIN_H

#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * @brief Adds every module as a plugin.  Call before plib_plugin_start_all.
     *
     * The developer tools are left out when petelib is built with `PETELIB_NO_DEVTOOLS`.
     * @param registry Registry to add to.
     * @return false if one could not be added; see plib_plugin_get_error.
     */
    bool plib_builtin_add_all(plib_plugin_registry_t *registry);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_BUILTIN_H */
