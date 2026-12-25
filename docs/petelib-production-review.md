# petelib production review

*Consistent interfaces, plugins, hot reload and the road to a commercial release. 25 December 2026.*

## 1. Summary

petelib is a well-documented C99 library with a good plugin idea at its centre. It isn't ready for commercial use yet. Only one of its 13 modules is a plugin, there are two hot reload systems with different rules, and a damaged art file can make a 32-bit build read memory it doesn't own.

The foundation is worth keeping. Hot reload works today with a real Windows DLL: I replaced a running plugin with a new build and its saved state survived. Most of the work is to finish that idea and apply it everywhere.

**What I recommend, in order**

1. **Fix the confirmed bugs first** (section 3). Several can corrupt state or crash a shipped game.
2. **Add a small core** that owns memory, logging, errors, time and random numbers. Every module gets these from the core instead of from raylib or C globals.
3. **Give every module the same shape:** one versioned function table, one set of naming rules, one way to report errors (section 4).
4. **Make the game itself a plugin.** This removes the second hot reload system, which currently restarts the game and loses its state (section 6).
5. **Make reload all-or-nothing.** A bad build should leave the old one running, with its state untouched.
6. **Turn hot reload off in shipped builds.** Link the same plugins statically for release.
7. **Automate quality checks** before adding large features: builds on three systems, memory checkers, fuzzing and reload tests.

"AAA quality" is mostly about proof: tests, compatibility promises, platform support and tools. New features matter less than being able to show that the existing ones don't break.

### How I checked

I read every source file, header, test and build file. I then wrote small test programs outside the project and ran them against the current code (commit `e7435c6` plus the uncommitted clean-up changes). No library code was changed. Findings marked **Tested** were reproduced. Findings marked **Read** come from the code alone.

## 2. Where petelib stands today

The library has about 9,000 lines in `src/`, 131 public functions and 296 automated checks, all passing.

| Area | Today | Needed for a commercial release |
|---|---|---|
| Documentation | **Strong.** Every public function has a Doxygen comment | A published manual, a changelog and an upgrade guide |
| Plugin model | **Good start.** Descriptors, requirements, ordering, state blocks | Every module uses it; versioned function tables |
| Hot reload | **Works, with gaps.** State survives; bad builds aren't handled safely | All-or-nothing reload with rollback and automated tests |
| Interfaces | **Mixed.** At least five ways to report an error | One set of rules for all modules |
| Tests | **Partial.** Six modules have tests | Tests for all modules, on every supported system |
| Untrusted data | **Partial.** The fuzz run found no memory errors in 64-bit | Size limits, checked arithmetic, continuous fuzzing |
| Threads | **Missing.** No rules; some hidden shared data | Written thread rules, a job system, no hidden globals |
| Memory | **Missing.** Direct `malloc` in several modules | Replaceable allocator, budgets, leak reports |
| Platforms | **Desktop code only,** no automated builds | Windows, Linux and macOS builds on every change |
| Packaging | **Missing.** Source folder only | Versioned releases, install rules, stable binary interface |

### What to keep

- **The plugin descriptor.** The same plugin can be linked in or loaded from a file. That is what makes "hot reload while developing, static when shipping" possible.
- **Host-owned state blocks.** They are the right basis for keeping data across a reload.
- **Splitting device reading from logic,** as `plib_input_read_devices` and `plib_input_apply` do. It makes input testable without hardware.
- **Behavior trees shared between characters,** with separate per-character memory.
- **A self-contained Aseprite reader.** It has its own decompressor and a checksum test.

## 3. Problems to fix first

### 3.1 Safety and correctness

| # | Problem | Evidence | Fix |
|---|---|---|---|
| 1 | **A crafted `.ase` file can read outside memory in 32-bit builds.** The image size calculation wraps around to zero. Web builds are normally 32-bit too. | **Tested:** a 195-byte file triggered a heap over-read in a 32-bit Windows build. The 64-bit build rejects the same file. I didn't test a web build. | Check every size multiplication; set maximum canvas, cel and tileset sizes |
| 2 | **Damaged `.ase` files can ask for huge amounts of memory** | **Tested:** one damaged file requested about 11 TB | Same limits as above, checked before allocating |
| 3 | **`plib_read_take` accepts an oversized count** and leaves the reader at a negative position. `plib_write_bytes` has the same pattern. | **Tested** for reading with 7 bytes left; **Read** for writing | Compare with the space left: `count > size - at` |
| 4 | **`plib_write_string` with a negative limit corrupts the packet.** The length byte doesn't match the bytes written. | **Tested:** 300 characters written with a length byte of 44 | Treat a negative limit as zero |
| 5 | **`find_path` reports "no path" for routes longer than 8,192 cells** | **Tested:** a 140 × 140 maze failed although start and goal were connected | Size the buffer from the grid, or return a partial path |
| 6 | **The sprite atlas has no height limit.** Many graphics cards stop at 16,384 pixels. | **Tested:** 64 tall frames made a 24 × 32,016 atlas | Check the graphics limit and split into several textures |
| 7 | **Cooldowns drift, then freeze, in long sessions.** Each actor's clock is a `float`. | **Tested:** at 60 updates a second the clock ran almost twice as fast after 73 hours and stopped after 146. At 144 a second it stopped after 37. | Use `double`, or count ticks |
| 8 | **`plib_random_chance(1.0f)` can fail** | **Tested:** 100 failures in 1,000,000 rolls. Open since the 7 December review. | Make a chance of 1.0 always succeed |
| 9 | **An actor without a tree crashes when ticked** | **Tested:** crashes in a debug build. The optimised build happened to survive. Open since 7 December. | Check the tree pointer before using it |

These items from the 7 December review also still look open in the code:

- arpeggio steps can be read past the end of their array
- Linux and macOS miss a rebuild made within the same second
- two threads loading their first `.ase` files can clash
- oversized network packets behave differently on Windows and Linux
- the demo's tag preview starts from the wrong tag

The pathfinding bug from that review is fixed and has a test.

### 3.2 Hot reload and plugins

| # | Problem | Evidence |
|---|---|---|
| 10 | **Changed state layouts are accepted if the size is the same.** Swapping two fields turned a score of 100 into 1,075,838,976. | **Tested** |
| 11 | **A failed reload isn't undone.** The old build is already gone when the new build's `reload` hook runs, so the plugin keeps running in a failed state. | **Tested** |
| 12 | **A broken library file fails silently.** `plib_plugin_poll` reported 0 failures and an empty error, and the loader keeps retrying. | **Tested** |
| 13 | **New requirements are ignored on reload.** A build that needed a missing plugin was accepted. | **Tested** |
| 14 | **The same library can't be loaded twice.** Both copies use the same temporary file name. Running a server and a client from one folder would hit this too. | **Tested** with two registries |
| 15 | **Old code gets no warning before it is unloaded.** It can't stop its threads or remove its callbacks. | **Read** |
| 16 | **Each DLL gets its own copy of petelib's hidden data.** Seeding the noise generator in the host had no effect in the plugin. | **Tested** |
| 17 | **C++ plugins can't be loaded.** The entry point macro lacks `extern "C"`, so the exported name is changed. | **Tested** |
| 18 | **Console commands can't be removed.** A command registered by a plugin still points at the old code after a reload. | **Read** |
| 19 | **Reloading the game restarts it.** The game host clears the state, closes the window and opens a new one. `state_version` exists but is never read. | **Tested** with a stand-in for raylib |
| 20 | **The game host can shut the game down twice** if the window closes while a new build is settling. | **Tested** the same way. Open since 7 December. |

No automated test loads or reloads a real library today, which is why these went unnoticed.

## 4. Consistent interfaces

### 4.1 What differs now

| Topic | Examples in petelib today |
|---|---|
| Reporting errors | `false` with no reason (navigation, net); a log line (Aseprite); a global error string (hot reload); a string in the registry (plugins); silently ignored (behavior styles) |
| Creating and cleaning up | `init`/`shutdown`, `load`/`unload`, `open`/`close`, `begin`/`flush`, or `init` with no matching cleanup |
| Reaching a module | Navigation only through a function table; every other module only through direct calls |
| Names | `plib_draw_text_shadowed` and `plib_decay_velocity` don't name their module; `hot_reload` functions start with `plib_hot_module_`; both `nav` and `navigation` are used |
| Getters | `plib_plugin_get_error` but `plib_net_address_text` and `plib_input_held` |
| Yes/no fields | `is_open` and `is_started` but `open`, `finished` and `overflow` |
| Sizes | `size_t` in Aseprite and devtools; `int` in net |
| `NULL` arguments | Checked in behavior; not checked in input, console or Aseprite |
| Allocation | `malloc`, raylib's `RL_CALLOC` and raylib's `MemAlloc` |
| Dependencies | 9 of 13 module headers include `raylib.h`, so a raylib upgrade can break every plugin |

`petelib.h` also defines a macro called `CHECK`. That name is common in test libraries, so it should move to a private test header.

### 4.2 Rules for every module

1. **One name pattern:** `plib_<module>_<verb>_<thing>`, for example `plib_ui_draw_text`. Types use the same module word.
2. **One meaning per lifecycle word**
   - `create` / `destroy`: petelib allocates the object
   - `init`: the caller owns the memory and no cleanup is needed
   - `load` / `unload`: data from a file
   - `start` / `stop`: a plugin or service
3. **One error type.** Anything that can fail returns `plib_result_t`. The details go to the core's log, with the module's name.
4. **One argument order:** the object, then inputs, then outputs. Output names start with `out_`.
5. **Settings go in a struct** when a function needs more than four inputs. The first field is `struct_size`, so fields can be added later.
6. **Objects that own memory are opaque.** Small value types, such as a vector, stay plain structs.
7. **`size_t` for bytes, `int32_t` for counts and indices, `delta_seconds` for time steps.**
8. **`NULL` is always handled:** cleanup functions accept it; other functions return `PLIB_ERROR_INVALID_ARGUMENT`.
9. **No hidden shared data.** State lives in an object, in the plugin's state block or in the core.
10. **Every function documents its thread rule:** main thread only, any thread, or one thread per object.
11. **No raylib types in plugin tables.** Use petelib's own `plib_vec2_t`, `plib_vec3_t` and `plib_color_t`, and convert at the edge.

### 4.3 The shared core

The core is the one piece that is never reloaded. The host owns it and lends it to every plugin, which also fixes problem 16.

```c
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum plib_result_e
{
    PLIB_OK = 0,
    PLIB_ERROR_INVALID_ARGUMENT,
    PLIB_ERROR_OUT_OF_MEMORY,
    PLIB_ERROR_NOT_FOUND,
    PLIB_ERROR_CORRUPT_DATA,
    PLIB_ERROR_UNSUPPORTED,
    PLIB_ERROR_CAPACITY,
    PLIB_ERROR_VERSION_MISMATCH,
    PLIB_ERROR_WOULD_BLOCK,
    PLIB_ERROR_PLATFORM
} plib_result_t;

typedef enum plib_log_level_e
{
    PLIB_LOG_DEBUG,
    PLIB_LOG_INFO,
    PLIB_LOG_WARNING,
    PLIB_LOG_ERROR
} plib_log_level_t;

/** @brief Services the host lends to every plugin.  Never reloaded. */
typedef struct plib_core_api_s
{
    uint32_t struct_size;
    void *(*allocate)(size_t size, size_t alignment, const char *owner);
    void (*release)(void *memory);
    void (*log)(plib_log_level_t level, const char *module, const char *message);
    double (*time_seconds)(void);
    uint32_t (*random_u32)(uint64_t *stream);
    const void *(*find_api)(const char *name, uint16_t major, uint16_t minor);
} plib_core_api_t;
```

### 4.4 One module, written to the rules

Navigation is the closest to the target, so convert it first and use it as the pattern.

```c
#define PLIB_NAVIGATION_API_MAJOR 2
#define PLIB_NAVIGATION_API_MINOR 0

typedef struct plib_vec3_s
{
    float x;
    float y;
    float z;
} plib_vec3_t;

typedef struct plib_navigation_grid_s plib_navigation_grid_t; /* opaque */

typedef struct plib_navigation_grid_config_s
{
    uint32_t struct_size;
    int32_t width;
    int32_t height;
    float cell_size;
    plib_vec3_t origin;
    int32_t max_expansions;
} plib_navigation_grid_config_t;

typedef struct plib_navigation_path_s
{
    plib_vec3_t *points; /**< caller's buffer */
    int32_t capacity;
    int32_t count;
    bool is_complete; /**< false: stops short of the goal */
} plib_navigation_path_t;

typedef struct plib_navigation_api_v2_s
{
    uint32_t struct_size;
    plib_result_t (*grid_create)(const plib_navigation_grid_config_t *config,
                                 plib_navigation_grid_t **out_grid);
    void (*grid_destroy)(plib_navigation_grid_t *grid);
    plib_result_t (*grid_set_blocked)(plib_navigation_grid_t *grid, int32_t x, int32_t z,
                                      bool is_blocked);
    plib_result_t (*find_path)(plib_navigation_grid_t *grid, plib_vec3_t from, plib_vec3_t to,
                               plib_navigation_path_t *out_path);
} plib_navigation_api_v2_t;
```

A caller can now tell "no route" from "out of memory" or "buffer too small", which today all look the same.

## 5. Building every module as a plugin

### 5.1 Layers

```text
 Game            the game itself, also a plugin
 ------------------------------------------------------------------
 Feature plugins navigation  behavior  animation  audio  net  ui
                 input  console  devtools
 ------------------------------------------------------------------
 Backends        graphics, sound and devices through raylib today;
                 another backend later
 ------------------------------------------------------------------
 Core            memory  logs  errors  time  random  jobs  files
                 plugin registry  hot reload loader
```

Each layer may use only the layers below it. Plugins reach each other through `find_api`, never by linking directly.

### 5.2 What each module becomes

Not everything should be a plugin. Small, stateless functions gain nothing from it and would become slower to call.

| Module | Becomes | Main change |
|---|---|---|
| plugin, hot_reload | Part of the core | Never reloaded; merge the two error systems |
| math | Stays a plain library | Move random numbers to the core, with explicit streams |
| packet reading and writing | Stays a plain library | Fix the size checks; move out of the socket header |
| navigation | Plugin | New function table, own vector type |
| behavior | Plugin | Look up callbacks by name so they can be reconnected after a reload |
| input | Plugin + device backend | Several players, rebinding, mouse and touch |
| console | Plugin | Remove commands by owner; settings variables |
| aseprite | Split in three | File reader (no raylib), sprite (graphics backend), animation player |
| synth | Plugin | Noise state per voice; stop the audio callback before a reload |
| net | Plugin | Sockets as a backend; reliability and security above it |
| ui | Plugin | Custom fonts, layout, translated text |
| devtools | Plugin, development only | Left out of shipped builds |
| game_module, game_host | Replaced | The game becomes an ordinary plugin |

### 5.3 A better plugin descriptor

This is binary interface version 2. The new parts are the state version, the `suspend` and `resume` hooks, state migration and an optional per-frame update.

```c
typedef struct plib_plugin_context_v2_s
{
    const plib_core_api_t *core;
    void *host;
    void *state;
} plib_plugin_context_v2_t;

typedef struct plib_plugin_requirement_v2_s
{
    const char *name;
    uint16_t major; /**< must match exactly */
    uint16_t minor; /**< lowest acceptable */
} plib_plugin_requirement_v2_t;

typedef struct plib_plugin_desc_v2_s
{
    uint32_t abi_version; /**< always first, so any version can be recognised */
    uint32_t struct_size;
    const char *name; /**< for example "plib.navigation" */

    const void *api;
    uint32_t api_size;
    uint16_t api_major; /**< raise when callers must change */
    uint16_t api_minor; /**< raise when functions are added at the end */

    size_t state_size;
    uint32_t state_version; /**< raise when any stored layout changes */

    const plib_plugin_requirement_v2_t *requirements;
    uint32_t requirement_count;

    plib_result_t (*start)(const plib_plugin_context_v2_t *context);
    void (*stop)(const plib_plugin_context_v2_t *context);

    /** @brief Old code, before a swap: join threads, remove callbacks. */
    plib_result_t (*suspend)(const plib_plugin_context_v2_t *context);
    /** @brief The code that will keep running: put them back. */
    plib_result_t (*resume)(const plib_plugin_context_v2_t *context);
    /** @brief New code: convert state written by an older version. */
    plib_result_t (*migrate)(const plib_plugin_context_v2_t *context, const void *old_state,
                             size_t old_size, uint32_t old_version);

    void (*update)(const plib_plugin_context_v2_t *context, float delta_seconds);
} plib_plugin_desc_v2_t;
```

`state_version` must cover everything the plugin keeps in memory, including separately allocated objects. Navigation shows why: its grids are allocated outside the state block, so today a layout change to them would go unnoticed.

### 5.4 Function tables that stay valid

Today callers must fetch a plugin's function table again every frame, because it moves when the plugin reloads. That is easy to forget.

Instead, the registry should keep its own copy of each table in host memory and overwrite the contents after a reload. The address never changes, so callers can fetch it once. The rules are:

- the table holds only `struct_size` and function pointers
- a new major version isn't swapped in; it needs a restart
- new functions go at the end, and the registry reserves space for them
- the registry updates all tables at one safe point in the frame, while no plugin code is running

## 6. Safe hot reload

### 6.1 The reload sequence

The old build stays loaded until the new one has proved that it works.

1. **Notice** a new build and wait until the file stops changing.
2. **Copy and load** it under a name unique to this process, beside the old one.
3. **Check** the interface version, name, function table version, requirements and state version. If anything fails, unload the new build and report why.
4. **Suspend** the old code: finish jobs, join threads, remove callbacks.
5. **Protect the state.** If the state version is unchanged, save a copy of the bytes and keep the block where it is. Otherwise, let the new build `migrate` into a new block.
6. **Resume** with the new code.
7. **Commit:** update the function tables, tell dependent plugins, then unload the old build.
8. **Or roll back:** restore the saved state, resume the old code, unload the new build and show the error on screen.

The saved copy covers only the state block. A `resume` hook must therefore finish anything that can fail before it changes separately allocated objects.

### 6.2 Rules for plugin code

- Don't keep function pointers or string literals in saved state. Store names or numbers and look them up in `resume`.
- Don't use `static` variables for anything that matters. They reset on every reload.
- Tag every callback, console command, job and timer with its owner. The core can then remove leftovers and name the plugin that forgot them.
- Release memory through the core, never with a different module's `free`.

### 6.3 Developer experience

- **Unique debug symbol files.** Visual Studio's debugger can keep the old `.pdb` file locked after a DLL is unloaded, which blocks the next build. Developers report this on [Microsoft Q&A](https://learn.microsoft.com/en-us/answers/questions/653825/pdb-files-locked-by-vs2019). A common workaround is to give each build its own `.pdb` name ([Handmade Network](https://hero.handmade.network/forums/code-discussion/t/1121/p/6394)), but one [cr.h report](https://github.com/fungos/cr/issues/12) says that isn't always enough, so test it with your Visual Studio version.
- **On-screen status:** the plugin, build number, time taken, and any error.
- **Asset reload with the same watcher.** Start with `.ase` files: save in Aseprite and see the change in the running game.
- **A reload stress mode** that reloads every plugin every few seconds during automated play.

### 6.4 Shipping

Shipped builds should link every plugin statically and leave the file-watching and library-loading code out completely.

- It removes a way to inject code by replacing a DLL.
- Some platforms restrict loading code at run time. Apple's [App Review Guidelines](https://developer.apple.com/app-store/review/guidelines/) (2.5.2), for example, limit apps that download or run new code.
- The compiler can optimise across modules.

A single build option should switch between the two. Automated tests must run in both modes, because static builds hide reload bugs and shared builds hide linking bugs. The entry point macro must also compile to nothing in static builds, or two plugins would export the same name.

If players should be able to add mods later, use a sandboxed scripting language instead of native plugins.

## 7. What production quality requires

### Build and release

- Build and test every change on Windows, Linux and macOS, in debug and release.
- Treat warnings as errors in petelib's own code.
- Run AddressSanitizer and UndefinedBehaviorSanitizer on every change, and ThreadSanitizer once there are threads.
- Add install rules and a CMake package, version macros, a changelog and tagged releases.
- Turn tests off when a game includes petelib. The comment in `CMakeLists.txt` says they are off, but the option is on.
- Remove your personal folder path from `CMakeLists.txt` and the demo.
- Review the raylib version. The project pins 5.5, and 6.2 is the newest tag. Test the upgrade as its own change.

### Tests

- Cover the modules without tests: console, devtools, hot reload, game host, math, synth and UI.
- Turn each problem in section 3 into a test before fixing it.
- Keep fuzz tests for `.ase` files, packets, console input and save files. My two-minute run made 156,206 damaged files and found no memory errors in the 64-bit loader, with allocations capped at 256 MB. That is encouraging but short.
- Compare rendered frames with approved images.
- Record speed and memory on every change, and fail the build on large regressions.

### Speed and memory

These are single measurements on this PC, in a release build. Treat them as a starting point.

| Measurement | Result | What it means |
|---|---|---|
| Load `battle_mercia.ase` and build its atlas | about 27 ms | Longer than a 60 fps frame (16.7 ms), so loading needs a background thread |
| Find a path on a 256 × 256 grid, 22% blocked | about 0.4 ms on average | About 40 searches would fill a 60 fps frame; spread them over frames or threads |
| Rebuild regions on that grid | about 1 ms | Fine for occasional door changes, too slow for many each frame |
| Memory per AI character | 3,744 bytes | Fixed, even for a tiny tree; size it from the tree instead |

### Security

- Treat every file and packet as hostile: limits first, then checked arithmetic, then parsing.
- The network layer has no encryption, sender checks or flood protection. Adopt an established library instead of writing this part.
- Publish a contact address and a process for security reports.

### Legal

This isn't legal advice; have a lawyer check it before you sell anything.

- **Decompression code.** The source says it follows Mark Adler's `puff.c`. If it was adapted from that code, [its licence](https://github.com/madler/zlib/blob/develop/contrib/puff/puff.h) says the copyright notice must stay in the source. petelib names the author but doesn't include the notice.
- **Your own licence.** petelib uses the MIT licence, so anyone who receives it may copy and resell it. Decide whether that suits a commercial product.
- **Test art.** The demo and some tests use the Mercia sprites from Wargroove. They aren't in the repository, but use your own art before you distribute the demo or show it publicly.
- Add a list of third-party components and their licences to each release.

### Platforms

raylib covers desktop, web and Android. Console support is a separate project: the raylib 5.0 release notes list a [closed-source Nintendo Switch backend](https://raysan5.itch.io/raylib/devlog/637302/raylib-50-released-10th-anniversary-edition), and I found no official Xbox support. The backend layer in section 5.1 keeps that option open without tying petelib to raylib forever.

## 8. Features to consider

Size is relative effort: S, M or L. "Adopt" means use an established library behind a petelib plugin.

### Needed for most commercial games

| Feature | Why | Size | Build or adopt |
|---|---|---|---|
| Background asset loading | Loading one sprite file already takes longer than a frame | L | Build |
| Job system | Loading, pathfinding and AI can share the processor's cores | M | Build small or adopt |
| Save system | Versioned saves, safe against crashes and damaged files | M | Build |
| Settings variables | Tunable values that work in the console and in files | S | Build on the console |
| Input rebinding and local multiplayer | Today all gamepads merge into one player | M | Build |
| Audio mixer | Groups, volume, fades and limits; the synth only makes sounds | M | Build on raylib audio |
| Text and translation | Text drawing uses only raylib's default font | L | Adopt text shaping |
| Event messages between plugins | Lets plugins react without calling each other | S | Build |
| Profiler markers and crash reports | You can't fix what you can't see on players' machines | M | Adopt, for example Tracy |

### Strong additions to what exists

| Feature | Builds on | Size |
|---|---|---|
| Live behavior tree viewer | `plib_behavior_actor_get_active_path` | S |
| Behavior trees in data files, with reload | behavior | M |
| Path costs, crowd avoidance and paths spread over frames | navigation | M |
| Animation events and blending between tags | Aseprite player | M |
| Nine-patch panels from Aseprite slices | Aseprite, UI | S |
| All Aseprite blend modes | Aseprite | S |
| Snapshot and delta updates for multiplayer | packets, batches | L |
| Record and replay | input frames, core random streams | M |

### Later, if there is demand

- a scene or entity system
- particles, camera and tweening helpers
- a scripting language for mods
- an in-game editor
- store features such as achievements and cloud saves

### What not to build

Encryption, text shaping, 3D navigation meshes and physics are hard to get right and already well solved. Put existing libraries behind petelib plugins instead.

## 9. Roadmap

Finish each phase before starting the next. Later phases depend on earlier ones.

| Phase | Work | Finished when |
|---|---|---|
| **1. Make it safe** | Fix problems 1–9; remove personal paths; turn tests off for games | Each problem has a test; fuzzing runs without memory errors in 32-bit and 64-bit |
| **2. Automate** | Builds and tests on three systems, sanitizers, a real-library reload test | A broken change can't be merged unnoticed |
| **3. Core and rules** | Core services, result codes, interface rules, navigation converted | Navigation uses no raylib types and no direct `malloc` |
| **4. Safe reload** | New descriptor, stable tables, rollback, migration, debug symbol names | Problems 10–18 are fixed; 1,000 automatic reloads without a leak or a crash |
| **5. Convert the rest** | Remaining modules, then the game as a plugin | One plugin system; problems 19 and 20 gone; the game keeps its state across a reload |
| **6. Commercial basics** | Asset loading, jobs, saves, settings, input, audio, crash reports | A small complete game ships using only public interfaces |
| **7. Version 1.0** | Freeze interfaces, manual, packages, licence review | Written compatibility promise and support policy |

**Start with phase 1.** Problems 1 to 4 are small fixes in two files and remove the most serious risks.

### Decisions only you can make

1. **What are you selling:** the library, or games made with it? That decides the licence and how strict the compatibility promise must be.
2. **Which platforms must version 1.0 support?** Consoles would move the backend layer much earlier.
3. **May version 2 break existing games?** I recommend yes, once, with a short upgrade guide. The current version is 0.1.0, so this is the cheapest time.

## Appendix: test details

- **Compiler:** Visual Studio 18 (MSVC 14.52) on 64-bit Windows 11, with raylib 5.5.
- **Reload tests:** one plugin built in five variants and swapped while a host was running.
- **Game host tests:** the real host code with a small stand-in for raylib, so no window was opened.
- **32-bit test:** AddressSanitizer reported a heap buffer overflow in `blend_normal`, called from `plib_aseprite_render_frame`.
- **Fuzzing:** two minutes on the `.ase` reader and packet reader with AddressSanitizer, starting from three valid files. Canvases of 2,048 pixels or more were skipped.
- **Code samples:** the C code in sections 4 and 5 compiles without warnings as C and as C++. It is a design proposal and hasn't been implemented or run.
- **Not tested:** Linux, macOS, web, consoles, real network conditions, and long play sessions with a real game.
