# petelib
A library of game functionality for games built on raylib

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

## Tests

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

GitHub runs the same tests on Windows, Linux and macOS for every push to
`main` and every pull request (`.github/workflows/ci.yml`).

| CMake option | Effect |
|---|---|
| `PETELIB_BUILD_TESTS` | Builds the tests. Off when a game includes petelib. |
| `PETELIB_WARNINGS_AS_ERRORS` | Fails the build on any warning in petelib. |
| `PETELIB_SANITIZE` | `address` finds memory errors; GCC and Clang also take `address,undefined`. Use a Release build with Visual Studio. |
| `PETELIB_MERCIA_DIR` | Folder with the Mercia `.ase` files, for the checks and demo that use them. |

`petelib_test_fuzz <seconds> <seed>` feeds damaged files and packets to the
readers for as long as you like. To repeat a failure, pass the seed it printed.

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

With `petelib_add_game_host(host game)` in CMake, the whole game is a plugin: change
its code, rebuild, and go on playing. The window stays open. Games that use
`petelib_game.h` also keep their state; games on the older `petelib_game_module.h`
start over.

[docs/interface-rules.md](docs/interface-rules.md) lists the plugins and explains how
to write one, and how to move from the older plugin and game interfaces.
