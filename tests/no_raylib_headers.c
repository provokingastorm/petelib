/**
 * @file no_raylib_headers.c
 * @brief Only compiled: the plugin interfaces must not need raylib.
 */

#include "petelib_archive_api.h"
#include "petelib_aseprite_api.h"
#include "petelib_assets_api.h"
#include "petelib_audio_api.h"
#include "petelib_behavior_api.h"
#include "petelib_builtin.h"
#include "petelib_console_api.h"
#include "petelib_core.h"
#include "petelib_crash_api.h"
#include "petelib_crowd_api.h"
#include "petelib_devtools_api.h"
#include "petelib_game.h"
#include "petelib_input_api.h"
#include "petelib_jobs_api.h"
#include "petelib_messages_api.h"
#include "petelib_net_api.h"
#include "petelib_plugin.h"
#include "petelib_profiler_api.h"
#include "petelib_replay_api.h"
#include "petelib_save_api.h"
#include "petelib_settings_api.h"
#include "petelib_synth_api.h"
#include "petelib_text_api.h"
#include "petelib_ui_api.h"

#ifdef RAYLIB_H
#error A plugin interface includes raylib.h.
#endif

int petelib_no_raylib_headers(void);
int petelib_no_raylib_headers(void)
{
    return 0;
}
