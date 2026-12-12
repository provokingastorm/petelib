/*
 * petelib.h
 * ----------------------------------------------------------------------------
 * Small C99 utility library shared by the raylib remakes.  It sits on top of
 * raylib and below the games: math, randomness, text drawing and AI helpers
 * that are not tied to any one game.
 *
 * This is the umbrella header: include it to get every module, or include a
 * single module header directly.
 *
 *   petelib_synth.h       procedural audio synthesis
 *   petelib_math.h        Vector2 helpers, random floats and chance rolls
 *   petelib_navigation.h  generic grid navigation and A* plugin
 *   petelib_ui.h          UI drawing: shadowed / aligned text
 *   petelib_behavior.h    Halo 2 style behavior trees
 *   petelib_console.h     in-game command prompt and history
 *   petelib_devtools.h    shared CLI and screenshot helpers
 *   petelib_hot_reload.h  reloading game code from a shared library
 *   petelib_game_module.h common hot-reload game module interface
 *   petelib_plugin.h      subsystems as static or shared library plugins
 *   petelib_net.h         UDP sockets, packet helpers, and a headless clock
 *   petelib_input.h       keyboard + gamepads -> one virtual pad
 *   petelib_aseprite.h    Aseprite (.ase) loader, sprite atlas and tag player
 *
 * Conventions (same as the games)
 *   - Every public identifier is snake_case with a `plib_` prefix.
 *   - Tiny value types (Vector2, Color, int, float) are passed by value.
 *   - No game specific constants: anything tunable is a parameter.
 * ----------------------------------------------------------------------------
 */

#ifndef PETELIB_H
#define PETELIB_H

#include <stdio.h>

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

/* Test check helper. The caller supplies checks_run and checks_failed counters. */
#define CHECK(condition)                                                           \
    do                                                                             \
    {                                                                              \
        checks_run += 1;                                                           \
        if (!(condition))                                                          \
        {                                                                          \
            checks_failed += 1;                                                    \
            printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);            \
        }                                                                          \
    } while (0)

#endif /* PETELIB_H */
