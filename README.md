# petelib
A C99 library for games built on raylib: change a game's code while it runs, saves,
settings, a sound mixer, background loading, pathfinding, behavior trees, networking
and crash reports.

| Document | For |
|---|---|
| [Manual](docs/manual.md) | Your first game, shipping it, and every module |
| [Compatibility and support](docs/compatibility.md) | What stays the same, supported systems, support |
| [Interface rules](docs/interface-rules.md) | Writing plugins; moving from older interfaces |
| [Changelog](CHANGELOG.md) | What changed |
| [Security](SECURITY.md) | Reporting a problem |
| [Third-party notices](THIRD_PARTY_NOTICES.md) | Include them with your game |

## In-game command console

Include `petelib_console.h` (or `petelib.h`) and keep one
`plib_console_t` alive for the game session. Register callbacks during setup:

```c
static void echo(plib_console_t *console, int argc, const char *const *argv, void *user)
{
    (void)user;
    plib_console_print(console, argc == 1 ? argv[0] : "Usage: echo <message>");
}

static plib_console_t console;

// During game setup:
plib_console_init(&console);
plib_console_register(&console, "echo", echo, NULL);
```

Call `plib_console_update(&console)` once per frame before reading gameplay
input. When it returns true, skip gameplay input for that frame. Call
`plib_console_draw(&console)` last, inside your usual drawing block and outside
camera and scissor modes.

A plugin that can be reloaded or stopped should register its commands with
`plib_console_register_owned(&console, "my_plugin", ...)` and remove them with
`plib_console_unregister_owner(&console, "my_plugin")`. Otherwise the console would
call code that is no longer there.

Press the grave/tilde key to open or close the console. Try
`echo "hello world"` and press Enter. Up and Down recall recent commands.
Arguments support single and double quotes. Command history is kept in memory
for the current session, up to 32 entries.

## The core

`petelib_core.h` holds what every module shares: result codes, memory, the log, a
clock, random streams and a list of function tables. Setting it up is optional:

```c
plib_core_init(NULL); /* or a plib_core_config_t with your own allocator and log */
...
plib_core_shutdown(); /* logs every allocation that was not released */
```

New modules follow [the interface rules](docs/interface-rules.md).

## What a whole game needs

| Module | For |
|---|---|
| `petelib_assets_api.h` | Files loaded in the background. Save a picture in Aseprite and the running game shows it. |
| `petelib_audio_api.h` | Sound and music: volume groups, fades, limits, priorities |
| `petelib_input_api.h` | One pad per player, changeable keys, mouse and touch |
| `petelib_settings_api.h` | Settings for menus, a text file and the console |
| `petelib_save_api.h` | Saves with a version, a checksum and a backup |
| `petelib_archive_api.h` | Structs as binary, JSON or XML files, with lists and pointers |
| `petelib_jobs_api.h` | Work on other threads |
| `petelib_crash_api.h` | Crash reports |
| `petelib_text_api.h` | Texts in several languages, with plural forms |
| `petelib_replay_api.h` | Records input and plays it again |
| `petelib_profiler_api.h` | Where a frame's time goes, on screen or as a trace file |

[examples/star_catcher](examples/star_catcher) uses most of them in a small complete
game: menus in two languages, music, changeable keys, a saved best score, sprites from
Aseprite, a thief whose behavior tree is a text file, and rounds you can watch again. To
build it as a game to ship:

```sh
cmake -S . -B build-ship -DPETELIB_HOT_RELOAD=OFF
cmake --build build-ship --config Release
```

The result is in `build-ship/ship/star_catcher`. To change its code while it runs,
configure with `-DBUILD_SHARED_LIBS=ON` instead, start `star_catcher` from `bin`, and
build again after a change.

## Tests

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The tests are in the repository, not in the package. GitHub runs the same tests on Windows, Linux and macOS for every push to
`main` and every pull request (`.github/workflows/ci.yml`).

| CMake option | Effect |
|---|---|
| `PETELIB_BUILD_TESTS` | Builds the tests and the example. Off when a game includes petelib. |
| `PETELIB_HOT_RELOAD` | Turn it off for a build to ship. See [a game to ship](docs/interface-rules.md#a-game-to-ship). |
| `PETELIB_WARNINGS_AS_ERRORS` | Fails the build on any warning in petelib. |
| `PETELIB_SANITIZE` | `address` finds memory errors; GCC and Clang also take `address,undefined`. Use a Release build with Visual Studio. |
| `PETELIB_TEST_PACKAGE` | Also tests `find_package(petelib)` from a separate project. Takes some minutes. |
| `PETELIB_MERCIA_DIR` | Folder with the Mercia `.ase` files, for the checks and demo that use them. |

`petelib_test_fuzz <seconds> <seed>` feeds damaged files, packets, saves and settings to
the readers for as long as you like. To repeat a failure, pass the seed it printed.

## Plugins and hot reload

`petelib_plugin.h` runs game subsystems as plugins, compiled in or loaded from a
shared library. Rebuild a library while the game runs and its new code is swapped
in, with its state kept. If the new build doesn't fit or fails to start, the old
one goes on and the error is logged.

```c
static plib_plugin_registry_t plugins;

plib_plugin_registry_init(&plugins, &game, NULL, 0);
plib_plugin_add_library(&plugins, "ai.dll", true);

if (!plib_plugin_start_all(&plugins))
{
    printf("%s\n", plib_plugin_get_error(&plugins));
}

/* Once per frame, when no plugin is running: */
plib_plugin_poll(&plugins, NULL);
plib_plugin_update_all(&plugins, GetFrameTime());
```

petelib's own modules are plugins too. `plib_builtin_add_all(&plugins)` adds them, and
`context->find_api` hands their function tables to yours.

With `petelib_add_game(my_game SOURCES main.c ASSETS assets)` in CMake, the whole game is
a plugin: change its code, rebuild, and go on playing. The window stays open. Games that use
`petelib_game.h` also keep their state; games on the older `petelib_game_module.h`
start over.

[docs/interface-rules.md](docs/interface-rules.md) lists the plugins and explains how
to write one, and how to move from the older plugin and game interfaces.
