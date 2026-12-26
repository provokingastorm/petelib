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
