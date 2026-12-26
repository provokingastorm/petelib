# petelib interface rules

Every new module follows these rules, and older ones are converted one at a
time. `src/petelib_navigation.h` is the example to copy.

| Module | Follows the rules |
|---|---|
| core | Yes |
| navigation (version 2) | Yes |
| everything else | Not yet |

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

Rules 10 and 12 are checked for the converted modules: the
`petelib_no_raylib_check` target builds them without raylib, and the tests run
them with an allocator that fails at every step.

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
