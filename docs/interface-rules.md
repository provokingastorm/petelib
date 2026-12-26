# petelib interface rules

Every module follows these rules through its function table.
`src/petelib_navigation.h` is the example to copy.

| Plugin | Header | What it does |
|---|---|---|
| `plib.navigation` | `petelib_navigation.h` | Paths on a grid |
| `plib.behavior` | `petelib_behavior_api.h` | Behavior trees |
| `plib.input` | `petelib_input_api.h` | One virtual pad per player, rebinding |
| `plib.console` | `petelib_console_api.h` | The in-game console |
| `plib.aseprite` | `petelib_aseprite_api.h` | Reads Aseprite files, without a window |
| `plib.animation` | `petelib_aseprite_api.h` | Plays a file's tags |
| `plib.sprite` | `petelib_aseprite_api.h` | Draws a file's frames |
| `plib.synth` | `petelib_synth_api.h` | Renders sounds into buffers |
| `plib.net` | `petelib_net_api.h` | UDP sockets |
| `plib.ui` | `petelib_ui_api.h` | Draws text |
| `plib.devtools` | `petelib_devtools_api.h` | Screenshots; left out with `PETELIB_NO_DEVTOOLS` |
| `game` | `petelib_game.h` | Your game |

`plib_builtin_add_all` in `petelib_builtin.h` adds all of petelib's own. Math and
packets (`petelib_math.h`, `petelib_packet.h`) stay plain functions: they have
nothing to start, stop or keep.

The older functions, such as `plib_input_poll` or `plib_aseprite_load`, still work
and don't follow every rule: they take raylib types and mostly return `bool`. The
tables are thin layers over them. The plugin registry itself also still returns
`bool`.

## The rules

1. **Names:** `plib_<module>_<verb>_<thing>`, for example
   `plib_core_get_memory_stats`. Types start with the same module name. Inside a
   function table the prefix is left out: `navigation->find_path`.
2. **Lifecycle words mean one thing each:**
   - `create` / `destroy`: petelib allocates the object
   - `init` / `shutdown`: a service, set up once for the whole program
   - `init` alone: the caller owns the memory and nothing needs cleaning up
   - `load` / `unload`: data from a file
   - `start` / `stop`: a plugin
3. **Anything that can fail returns `plib_result_t`.** Mistakes in how a function
   is called are also logged. Normal answers, such as "no path", are not logged.
4. **Argument order:** the core if needed, then the object, inputs, outputs.
   Output names start with `out_`, and outputs are set even on failure.
5. **More than four inputs go in a struct** whose first field is `struct_size`. A
   field left at zero means its default, where one makes sense.
6. **Objects that own memory are opaque.** Small values stay plain structs.
7. **Number types:** `size_t` for bytes, `int32_t` for counts and indices,
   `float delta_seconds` for time steps, `double` for clocks.
8. **`NULL` never crashes.** `destroy` and `release` accept it. Other functions
   return `PLIB_ERROR_INVALID_ARGUMENT`, or `false` or 0 for simple questions.
9. **No hidden shared data.** State lives in an object, a plugin's state block or
   the core. A module is handed the core and never fetches it itself.
10. **Memory comes from the core,** with the module's name as its owner. No direct
    `malloc`.
11. **Every header says which threads may call it.**
12. **No raylib types in a function table.** Use `plib_vec2_t`, `plib_vec3_t` and
    `plib_color_t`.
13. **Versions:** raise the minor version when functions are added at the end of a
    table, and the major version when callers must change. The old major version
    stays available as a thin layer until the games have moved.

Rule 12 is checked by the `petelib_no_raylib_check` target, which builds every
plugin header without raylib. The tests run navigation and the Aseprite reader,
which allocate in several steps, with an allocator that fails at each of them.

## Moving from navigation version 1 to 2

Version 1 still works, and nothing has to change now. Both versions run the same
search.

| Version 1 | Version 2 |
|---|---|
| Plugin registry and `plib_plugin_get_api` | `plib_navigation_get_api_v2()`, or the core's `find_api` |
| `plib_nav_grid_t` | `plib_navigation_grid_t *` |
| `grid_init(&grid, width, ...)` | `grid_create(core, &config, &grid)` |
| `grid_shutdown` | `grid_destroy` |
| `set_blocked` | `grid_set_blocked` |
| `build_components` | `grid_build_regions` |
| `walkable` | `is_walkable` |
| `component_at`, `component_count` | `get_region`, `get_region_count` |
| `nearest_walkable` | `find_nearest_walkable` |
| `line_walkable` | `is_line_walkable` |
| `find_path` returns a count | Returns a result; the count and `is_complete` are in `plib_navigation_path_t` |
| `last_expansions` | `get_last_expansions` |
| `Vector3` | `plib_vec3_t` |

`find_path` now tells these apart: no path (`PLIB_ERROR_NOT_FOUND`), too few
points in the buffer (`PLIB_ERROR_CAPACITY`), a bad call
(`PLIB_ERROR_INVALID_ARGUMENT`), and a search that hit its limit (`PLIB_OK` with
`is_complete` false).

## Moving a plugin from version 1 to 2

Version 1 plugins still work, in the same registry as version 2 ones, and
nothing has to change now. `tests/safe_reload_plugin.c` is a complete version 2
example, and `tests/safe_reload_plugin.cpp` is one in C++.

| Version 1 | Version 2 |
|---|---|
| `plib_plugin_desc_t`, `PLIB_PLUGIN_ABI_VERSION` | `plib_plugin_desc_v2_t`, `PLIB_PLUGIN_ABI_VERSION_2`, plus `struct_size` |
| `plib_plugin_add_static` | `plib_plugin_add_static_v2` (`plib_plugin_add_library` takes both) |
| `version` | `api_major` and `api_minor` |
| `api`: any struct | `api` and `api_size`: a table that begins with `uint32_t struct_size` |
| `requirements`: a list ended by an empty entry | `requirements` and `requirement_count` |
| `load` returns `bool` | `start` returns `plib_result_t` |
| `unload` | `stop` |
| `reload` | `suspend` (old code), then `resume` (new code) |
| A changed state layout goes unnoticed if the size is the same | Raise `state_version`, and add `migrate` to keep the old state |
| `plib_plugin_get_api` every frame | `plib_plugin_find_api` once; the address stays the same |
| No access to the core | `context->core` |
| None | `update`, called by `plib_plugin_update_all` |

## Moving a game to the new game interface

The game host reloads your game when you rebuild it. A game on the older interface
(`petelib_game_module.h`) needs no changes, but starts over after every reload,
because its `init` runs again. The window stays open. To keep playing where you
were, make the game a version 2 plugin with `petelib_game.h`.
`tests/game_plugin.c` is a complete example.

| Older interface | New interface |
|---|---|
| `plib_game_module_api_t` | `plib_plugin_desc_v2_t` named `PLIB_GAME_PLUGIN_NAME`, with a `plib_game_api_t` as its `api` |
| `PLIB_GAME_MODULE_DEFINE_ENTRY(&api)` | `PLIB_PLUGIN_DEFINE_ENTRY(&descriptor)` |
| `configure` fills in a config | `start` calls `open_window` of the `plib_game_host_t` in `context->host` |
| `argc`, `argv` | `argument_count` and `arguments` of the same struct |
| `init` | The rest of `start` |
| `shutdown` | `stop`; the window is still open |
| `frame`, `exit_code` | `frame`, `get_exit_code` |
| Every reload starts a new game | The state is kept; `suspend` and `resume` run instead |

Three things to check before you rely on it:

- **Pointers into the game's code** go bad in a reload, and that includes
  constant strings and tables as well as functions. Set them again in `resume`.
- **Behavior trees** hold functions. With `plib.behavior`, call `tree_bind` in
  `resume`, and every actor goes on with what it was doing.
- **Static variables** start over in the new build. Move them into the state.

`petelib_add_game_host` in CMake is the same for both.

## Writing a plugin that can be reloaded

- **`suspend` removes everything that points at the plugin's code:** worker
  threads, callbacks and console commands. `resume` puts them back. Register
  commands with `plib_console_register_owned`, so that one call to
  `plib_console_unregister_owner` removes them.
- **Raise `state_version`** when the layout of anything kept across a reload
  changes, including memory from `context->core`.
- **A failed reload is undone, but only the state block is restored.** Do what can
  fail in `resume` and `migrate` before changing anything outside it.
- **Hidden data is per library.** Every plugin library that links petelib has its
  own copy of petelib's hidden data. For noise, keep the seed in the state block
  and use `plib_synth_noise_sample_from` or `plib_synth_render_voice_from`.
- **GCC and C++:** build plugins with `-fno-gnu-unique`, or Linux may keep old
  builds in memory.
- **Debug symbols (Windows):** each loaded copy gets its own `.pdb`, so a debugger
  does not block the next build. Code that reads symbols inside the game, such as
  a crash reporter, has to add the plugin's folder to its search path.

These changes need a restart, and the old build keeps running until then: a new
major version, functions removed from the table, more than about 64 functions
added since the start, a new `state_version` without `migrate`, and requiring a
plugin that is missing or starts later.
