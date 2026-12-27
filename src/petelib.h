/**
 * @file petelib.h
 * @brief Umbrella header: include it to get every petelib module.
 *
 * Small C99 utility library shared by the raylib remakes.  It sits on top of
 * raylib and below the games: math, randomness, text drawing and AI helpers
 * that are not tied to any one game.
 *
 * Include this header to get every module, or include a single module header
 * directly:
 *
 * - petelib_version.h: the version
 * - petelib_core.h: result codes, memory, log, clock and random streams
 * - petelib_synth.h: procedural audio synthesis
 * - petelib_math.h: Vector2 helpers, random floats and chance rolls
 * - petelib_navigation.h: grid navigation and A* paths
 * - petelib_ui.h: UI drawing: shadowed / aligned text
 * - petelib_behavior.h: Halo 2 style behavior trees
 * - petelib_console.h: in-game command prompt and history
 * - petelib_devtools.h: shared CLI and screenshot helpers
 * - petelib_hot_reload.h: reloading game code from a shared library
 * - petelib_game.h: the game as a plugin that the game host reloads
 * - petelib_game_module.h: the older game module interface
 * - petelib_plugin.h: subsystems as static or shared library plugins
 * - petelib_builtin.h: petelib's own modules as plugins; each has a
 *   petelib_<module>_api.h with its function table
 * - petelib_net.h: UDP sockets and a headless clock
 * - petelib_packet.h: packet readers and writers, reliable messages
 * - petelib_archive_raylib.h: saves and loads raylib's types as binary, JSON or XML
 * - petelib_input.h: keyboard + gamepads -> one virtual pad
 * - petelib_aseprite.h: Aseprite (.ase) loader, sprite atlas and tag player
 *
 * @par Conventions (same as the games)
 * - Every public identifier is snake_case with a `plib_` prefix.
 * - Tiny value types (Vector2, Color, int, float) are passed by value.
 * - No game specific constants: anything tunable is a parameter.
 */

#ifndef PETELIB_H
#define PETELIB_H

#include <stdio.h>

#include "petelib_version.h"
#include "petelib_core.h"
#include "petelib_synth.h"
#include "petelib_math.h"
#include "petelib_navigation.h"
#include "petelib_ui.h"
#include "petelib_behavior.h"
#include "petelib_console.h"
#include "petelib_devtools.h"
#include "petelib_hot_reload.h"
#include "petelib_plugin.h"
#include "petelib_net.h"
#include "petelib_input.h"
#include "petelib_aseprite.h"
#include "petelib_archive_api.h"
#include "petelib_archive_raylib.h"
#include "petelib_assets_api.h"
#include "petelib_audio_api.h"
#include "petelib_behavior_api.h"
#include "petelib_builtin.h"
#include "petelib_console_api.h"
#include "petelib_crash_api.h"
#include "petelib_crowd_api.h"
#include "petelib_game.h"
#include "petelib_jobs_api.h"
#include "petelib_messages_api.h"
#include "petelib_net_api.h"
#include "petelib_profiler_api.h"
#include "petelib_replay_api.h"
#include "petelib_save_api.h"
#include "petelib_settings_api.h"
#include "petelib_text_api.h"
#include "petelib_ui_api.h"

#endif /* PETELIB_H */
