# petelib manual

petelib is a C99 library for games built on [raylib](https://www.raylib.com). It
adds what raylib leaves out: a game you can change while it runs, saves, settings, a
sound mixer, background loading, pathfinding, AI, networking and crash reports.

- [Your first game](#your-first-game)
- [Change the code while it runs](#change-the-code-while-it-runs)
- [Ship it](#ship-it)
- [How the interfaces work](#how-the-interfaces-work)
- [Modules](#modules)
- [The older functions](#the-older-functions)
- [Problems and solutions](#problems-and-solutions)
- [Reference](#reference)

You need CMake 3.14 or later and a C compiler: Visual Studio 2022 or later, GCC or
Clang. CMake downloads raylib 6.2 if it isn't installed; for the older one, add
`-DPETELIB_RAYLIB_VERSION=5.5`. On Linux, raylib also needs the development packages of
X11, OpenGL and ALSA; `.github/workflows/ci.yml` in petelib's repository lists them for
Ubuntu.

## Your first game

Make a folder with two files. `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.14)
project(hello C)

find_package(petelib 1.0 REQUIRED)
petelib_add_game(hello SOURCES hello.c)
```

And `hello.c`:

<!-- code: examples/hello/hello.c -->
```c
/**
 * @file hello.c
 * @brief The smallest game: a dot that follows the arrow keys.  docs/manual.md explains it.
 */

#include <string.h>

#include "raylib.h"
#include "petelib.h"

#define SPEED 200.0f

/** @brief Everything the game remembers.  It is kept when the code is reloaded. */
typedef struct hello_s
{
    plib_vec2_t position;
    int32_t frames_left; /**< for --check; -1 otherwise */
} hello_t;

static plib_result_t start(const plib_plugin_context_v2_t *const context)
{
    hello_t *const hello = (hello_t *)context->state;
    const plib_game_host_t *const host = (const plib_game_host_t *)context->host;
    const bool is_check = host->argument_count > 1 && strcmp(host->arguments[1], "--check") == 0;
    const plib_game_config_t config = { .struct_size = sizeof(config), .is_windowed = !is_check, .width = 640, .height = 360, .target_fps = 60, .exit_key = KEY_ESCAPE, .title = "Hello" };

    hello->position = (plib_vec2_t){ 320.0f, 180.0f };
    hello->frames_left = is_check ? 3 : -1;
    return host->open_window(&config);
}

static bool frame(void *const state, const float delta_seconds)
{
    hello_t *const hello = (hello_t *)state;

    if (hello->frames_left >= 0)
    {
        return hello->frames_left-- > 0; /* --check: no window, and over after a few frames */
    }

    hello->position.x += (float)(IsKeyDown(KEY_RIGHT) - IsKeyDown(KEY_LEFT)) * SPEED * delta_seconds;
    hello->position.y += (float)(IsKeyDown(KEY_DOWN) - IsKeyDown(KEY_UP)) * SPEED * delta_seconds;

    BeginDrawing();
    ClearBackground(RAYWHITE);
    DrawCircle((int)hello->position.x, (int)hello->position.y, 20.0f, MAROON);
    EndDrawing();

    return !WindowShouldClose();
}

static const plib_game_api_t game_api = { .struct_size = sizeof(game_api), .frame = frame };

static const plib_plugin_desc_v2_t descriptor = {
    .abi_version = PLIB_PLUGIN_ABI_VERSION_2,
    .struct_size = sizeof(descriptor),
    .name = PLIB_GAME_PLUGIN_NAME,
    .api_major = PLIB_GAME_API_MAJOR,
    .api_minor = PLIB_GAME_API_MINOR,
    .api = &game_api,
    .api_size = sizeof(game_api),
    .state_size = sizeof(hello_t),
    .state_version = 1, /* raise it when hello_t changes */
    .start = start,
};

PLIB_PLUGIN_DEFINE_ENTRY(&descriptor)
```

Build it, and tell CMake where you unpacked petelib:

```sh
cmake -S . -B build -DBUILD_SHARED_LIBS=ON -DCMAKE_PREFIX_PATH=path/to/petelib
cmake --build build --config Release
```

The program is `build/bin/hello` (`build/bin/Release/hello.exe` with Visual Studio). A
few things to notice:

- **There is no `main`.** petelib's game host has it. It opens the window when `start`
  asks for one, and calls `frame` until that returns false.
- **Everything the game remembers is in one struct,** `hello_t`. The host keeps it, so
  it survives a new build of the code.
- **The descriptor** at the end tells the host what the game consists of.

`examples/star_catcher` is a complete game with menus in two languages, sound, saves,
settings and replays. Use it as a starting point for your own.

If your project contains petelib's source, `add_subdirectory(petelib)` does the same as
`find_package`.

## Change the code while it runs

Start the game, change `SPEED` in `hello.c`, and build again. Within a second the
running game uses the new value, and the dot stays where it was.

This needs `BUILD_SHARED_LIBS=ON`, so that the host and the game share one raylib. Three
rules keep it working:

1. **Raise `state_version` when the struct changes.** The host then refuses the new
   build until you restart, unless you add a `migrate` function.
2. **Don't keep pointers into your code** in the state. That includes functions and
   constant strings. If you must, set them again in `resume`.
3. **Static variables start over.** Put what should last in the state.

If a new build is broken, the old one goes on and the console says why.
[The interface rules](interface-rules.md#writing-a-plugin-that-can-be-reloaded) have the
details.

## Ship it

```sh
cmake -S . -B build-ship -DPETELIB_HOT_RELOAD=OFF -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=path/to/petelib
cmake --build build-ship --config Release
```

`build-ship/ship/hello` now holds one program, a copy of the folder you gave as `ASSETS`,
and `THIRD_PARTY_NOTICES.md`. Keep that last file with your game: the licences of raylib
and its parts ask for it.

Read [the list for shipping](interface-rules.md#a-game-to-ship) before you do, and keep
the debug symbols of every version you publish.

## How the interfaces work

Each module is a table of functions. You get the table once and call through it:

<!-- code: tests/test_manual.c#core -->
```c
plib_core_init(NULL); /* the game host does this for you */
core = plib_core_get_api();
jobs = plib_jobs_get_api();

if (jobs->create(core, NULL, &pool) != PLIB_OK)
{
    core->log(PLIB_LOG_ERROR, "my_game", "no job system");
    return 1;
}
```

The rules are the same everywhere:

- **What can fail returns a `plib_result_t`.** `PLIB_OK` is 0;
  `plib_result_get_text(result)` gives the reason in words. A mistake in a call is also
  written to the log.
- **Settings go in a struct that begins with `struct_size`.** Fields you leave out are 0
  and mean the default. Always set `struct_size`: it lets later versions add fields.
- **What you `create` you also `destroy`.** `NULL` is always fine there.
- **Memory comes from the core.** `plib_core_shutdown` tells you what was not freed, and
  who asked for it.

In a game with a host, the core is `context->core`, and `context->find_api` finds the
tables of other plugins, petelib's own included.

| Header | For |
|---|---|
| `petelib.h` | Everything, or include only the headers you need |
| `petelib_version.h` | The version, for example `PLIB_VERSION_TEXT` |
| `petelib_core.h` | Results, memory, log, clock, random numbers |
| `petelib_game.h`, `petelib_plugin.h`, `petelib_builtin.h` | Games and other plugins |

### Threads

The main thread creates, draws and destroys. Jobs, the mixer, saves and the core work
from any thread. Each header says what applies to it.

## Modules

The samples below leave out most error handling, to stay short. They use `core`, `jobs`
and `pool` from above.

### Settings

`petelib_settings_api.h` keeps named values for your menus, a text file that players can
edit, and the console.

<!-- code: tests/test_manual.c#settings -->
```c
const plib_settings_api_t *const settings_api = plib_settings_get_api();
const plib_setting_config_t music = { .struct_size = sizeof(music), .name = "audio.music", .description = "Music volume", .type = PLIB_SETTING_FLOAT, .default_number = 0.8, .minimum = 0.0, .maximum = 1.0 };
plib_settings_t *settings = NULL;

if (settings_api->create(core, &settings) == PLIB_OK)
{
    settings_api->add(settings, &music);
    settings_api->load(settings, "settings.txt"); /* PLIB_ERROR_NOT_FOUND on the first start is fine */
    settings_api->set_number(settings, "audio.music", 0.5);
    settings_api->save_in_background(settings, "settings.txt", jobs, pool);
}
```

A value outside its limits is moved to the nearest one, also when it comes from the file.

### Saves

`petelib_save_api.h` writes a version, a checksum and a backup with each save. A crash or
a power cut in the middle leaves the previous save intact.

<!-- code: tests/test_manual.c#save types -->
```c
#define SAVE_VERSION 2

typedef struct progress_s
{
    int32_t level;
    int32_t coins; /* new in version 2 */
} progress_t;
```

<!-- code: tests/test_manual.c#save write -->
```c
const plib_save_api_t *const save_api = plib_save_get_api();
const progress_t progress = { .level = 3, .coins = 120 };
const plib_save_write_t save = { .struct_size = sizeof(save), .path = path, .kind = "my_game", .version = SAVE_VERSION, .data = &progress, .size = sizeof(progress) };

save_api->write_in_background(core, &save, jobs, pool);
```

Use `get_folder` to find the right folder for the player's system. Reading it back:

<!-- code: tests/test_manual.c#save read -->
```c
plib_save_data_t loaded = { .struct_size = sizeof(loaded) };
progress_t restored = { .level = 1 };

if (save_api->read(core, path, "my_game", &loaded) == PLIB_OK)
{
    /* An older version is shorter: what it lacks stays 0. */
    if (loaded.version <= SAVE_VERSION && loaded.size <= sizeof(restored))
    {
        memcpy(&restored, loaded.data, loaded.size);
    }

    save_api->release(core, &loaded);
}
```

A struct in a file is only safe while its layout stays the same: use sized types such as
`int32_t`, add fields at the end, and raise the version each time.

### Structs as binary, JSON or XML

`petelib_archive_api.h` turns structs with texts, lists and pointers into a file and back.
You write one function for each type, and it both saves and loads:

<!-- code: tests/test_manual.c#archive types -->
```c
typedef struct player_s
{
    char name[32];
    int32_t lives;
    plib_vec2_t position;
    int32_t scores[8];
    int32_t score_count;
} player_t;

/** @brief Saves and loads a player. */
static plib_result_t visit_player(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    player_t *const player = (player_t *)value;
    uint32_t version = 0;

    api->begin_object(archive, name);
    api->visit_version(archive, "player", 2, &version);
    api->visit_string(archive, "name", player->name, sizeof(player->name));
    api->visit_i32(archive, "lives", &player->lives);
    api->visit_vec2(archive, "position", &player->position);

    if (version >= 2) /* older files don't have it */
    {
        api->visit_array(archive, "scores", api->get_basic_type(PLIB_ARCHIVE_I32), player->scores, 8, &player->score_count);
    }

    return api->end_object(archive);
}

static const plib_archive_type_t player_type = { sizeof(plib_archive_type_t), "player", sizeof(player_t), visit_player };
```

<!-- code: tests/test_manual.c#archive file -->
```c
const plib_archive_api_t *const archives = plib_archive_get_api();
const plib_archive_config_t config = { .struct_size = sizeof(config), .format = PLIB_ARCHIVE_JSON };
player_t loaded = { 0 };

archives->write_file(core, &config, "player.json", &player_type, &player);

if (archives->read_file(core, &config, "player.json", &player_type, &loaded) != PLIB_OK)
{
    /* The log says what was wrong with the file.  Don't use `loaded`. */
}
```

| Format | Use it for |
|---|---|
| `PLIB_ARCHIVE_BINARY` | Speed and size, on one kind of processor. Fields must come in the same order as when saved. |
| `PLIB_ARCHIVE_PORTABLE_BINARY` | The same, for files that move between processors |
| `PLIB_ARCHIVE_JSON` and `PLIB_ARCHIVE_XML` | Files that people read or edit: levels, settings, mods. Fields are found by name, in any order. |

For a player's progress, give the bytes to `plib.save`, which adds the checksum and the
backup:

<!-- code: tests/test_manual.c#archive save -->
```c
plib_archive_t *archive = NULL;
plib_save_write_t save = { .struct_size = sizeof(save), .path = path, .kind = "my_game", .version = 1 };

archives->create_writer(core, NULL, &archive); /* no config: binary */
visit_player(archives, archive, "player", (void *)&player);

if (archives->finish(archive, &save.data, &save.size) == PLIB_OK)
{
    plib_save_get_api()->write(core, &save);
}

archives->destroy(archive);
```

- **Errors:** an archive keeps its first error and ignores every call after it, so check
  only the last one.
- **Checks:** a damaged file can't crash the loader, but it can hold a player with -5
  lives. Check your values, and call `fail` when one is wrong.
- **Memory:** functions that end in `_allocated`, and those for pointers, load into memory
  from the core. Release it with `core->release`.
- **Pointers:** `visit_owned` is for the only pointer to an object, `visit_shared` for
  several pointers to one, and `visit_polymorphic` for a pointer to one of several types.

`petelib_archive_raylib.h` does the same for raylib's types: vectors, matrices, colors,
rectangles, cameras, rays, boxes, transforms and images.

The files are those of the C++ library [cereal](https://uscilab.github.io/cereal/) 1.3, so
tools written with it can read and write them.

### Jobs

`petelib_jobs_api.h` spreads work over the processor's cores.

<!-- code: tests/test_manual.c#jobs -->
```c
typedef struct blur_s
{
    const float *input;
    float *output;
} blur_t;

/** @brief Runs on several threads at once, each with other items. */
static void blur_range(void *const user, const int32_t first, const int32_t count)
{
    const blur_t *const blur = (const blur_t *)user;

    for (int32_t index = first; index < first + count; ++index)
    {
        blur->output[index] = (blur->input[index] + blur->input[index + 1]) * 0.5f;
    }
}
```

<!-- code: tests/test_manual.c#jobs run -->
```c
blur_t blur = { .input = input, .output = output };

jobs->run_parallel(pool, 4096, 256, blur_range, &blur); /* returns when all of it is done */
```

`submit` starts one job without waiting for it. Give your jobs an owner name, and wait for
them with `wait_for_owner` before your code is unloaded.

### Sound

`petelib_audio_api.h` mixes sounds in up to eight groups, each with its own volume.
`petelib_synth.h` and `petelib_synth_api.h` make sounds without any files.

<!-- code: tests/test_manual.c#audio -->
```c
const plib_audio_api_t *const audio = plib_audio_get_api();
const plib_synth_voice_t beep = { .oscillator = PLIB_SYNTH_OSCILLATOR_SQUARE, .frequency_start = 880.0f, .duration = 0.1f, .volume = 0.3f };
plib_audio_t *mixer = NULL;
plib_audio_sound_t *sound = NULL;

plib_synth_render_voice(buffer, 4800, 0, &beep, PLIB_AUDIO_SAMPLE_RATE, false);

for (int index = 0; index < 4800; ++index)
{
    samples[index] = plib_synth_limit_sample(buffer[index]);
}

const plib_audio_samples_t data = { .struct_size = sizeof(data), .samples = samples, .frame_count = 4800, .channel_count = 1, .sample_rate = PLIB_AUDIO_SAMPLE_RATE };

if (audio->create(core, NULL, &mixer) == PLIB_OK && audio->sound_create(mixer, &data, &sound) == PLIB_OK)
{
    const plib_audio_play_t play = { .struct_size = sizeof(play), .sound = sound, .group = GROUP_EFFECTS, .max_overlap = 4 };

    audio->open_device(mixer); /* after the window; without a sound card the game goes on */
    audio->set_group_volume(mixer, GROUP_MUSIC, 0.5f, 0.0f);
    audio->play(mixer, &play, NULL);
}
```

`sound_decode` reads `.wav`, `.ogg`, `.mp3` and `.qoa` files. For music, set `is_looping`;
the loop has no gap. `set_group_paused` holds the music while a menu is open.

### Assets

`petelib_assets_api.h` loads files in the background and hands them over when they are
ready.

<!-- code: tests/test_manual.c#assets -->
```c
const plib_assets_api_t *const assets_api = plib_assets_get_api();
const plib_assets_config_t config = { .struct_size = sizeof(config), .pool = pool, .folder = folder, .is_watching = is_development };
plib_assets_t *assets = NULL;
plib_asset_t level = PLIB_ASSETS_NONE;

if (assets_api->create(core, &config, &assets) == PLIB_OK)
{
    assets_api->request(assets, PLIB_ASSET_FILE, "manual_level.txt", &level);
}
```

<!-- code: tests/test_manual.c#assets frame -->
```c
assets_api->update(assets, 0.002f); /* once per frame; spends about 2 ms */

if (assets_api->get_state(assets, level) == PLIB_ASSET_READY)
{
    size_t size = 0;
    const char *const text = (const char *)assets_api->get_file(assets, level, &size);

    is_level_seen = size == 5 && strcmp(text, "walls") == 0;
}
```

`get_progress` is made for a loading screen. With `is_watching`, a file you save again is
loaded again while the game runs. Take its value from the host's `is_development`.

### Aseprite

`petelib_aseprite_api.h` reads `.ase` and `.aseprite` files directly, with their layers,
tags and slices. Request one as `PLIB_ASSET_SPRITE`, play its tags with `plib.animation`
and draw it with `plib.sprite`. `examples/star_catcher` shows it in use.

For buttons and windows of any size, make a slice in Aseprite and turn on "9-slices" in its
properties. `draw_panel` keeps its corners as they are and stretches the rest. `layout_panel`
tells you where the inside is, for your text.

### Input

`petelib_input_api.h` turns the keyboard and gamepads into one virtual pad per player.
Players can change their keys: `detect_binding` waits for the next key,
`format_binding` makes a text for the settings file, and `describe_binding` one to show.
`describe_binding_with` takes the names from your game, for other languages:
`examples/star_catcher` keeps them in its text file.
Call `pad_poll` once per frame and `pad_end_step` after each simulation step.

### Record and replay

`petelib_replay_api.h` records what the players press, to play the same game again: for bug
reports, automatic tests and demos.

<!-- code: tests/test_manual.c#replay record -->
```c
const plib_replay_api_t *const replays = plib_replay_get_api();
const plib_replay_config_t config = { .struct_size = sizeof(config), .kind = "my_game", .version = 1, .pad_count = 1, .seed = 1234 };
plib_replay_t *replay = NULL;

replays->create(core, &config, &replay);

/* Every step, after pad_poll: */
plib_replay_step_t step = { .struct_size = sizeof(step), .delta_seconds = delta_seconds };

step.samples[0].struct_size = sizeof(step.samples[0]);
input->pad_get_sample(pad, &step.samples[0]);
step.check = replays->hash(&world, sizeof(world), 0);
replays->add_step(replay, &step);
update_world(&world, pad, step.delta_seconds);

/* At the end: */
replays->save(replay, "last_round.replay");
replays->destroy(replay);
```

<!-- code: tests/test_manual.c#replay play -->
```c
if (replays->load(core, "last_round.replay", "my_game", 1, &replay) == PLIB_OK)
{
    start_world(&world, 1234); /* the seed is in get_info */

    for (int32_t index = 0; replays->get_step(replay, index, &step) == PLIB_OK; ++index)
    {
        is_same = is_same && step.check == replays->hash(&world, sizeof(world), 0);
        input->pad_apply(pad, &step.samples[0]); /* instead of pad_poll */
        update_world(&world, pad, step.delta_seconds);
    }
}
```

This works when the game depends on nothing but the input and the seed. So take random
numbers from streams (`random_u32` in the core, `actor_set_random` for behavior trees), and
don't let the clock or a loading file decide anything. `check` finds the first step where
the game went another way. `examples/star_catcher` records every round: all that decides how
it goes on is in one struct, `round_t`.

### Translated text

`petelib_text_api.h` reads one text file per language:

```text
# de.txt
menu.play = Spielen
stars.one = {count} Stern
stars.other = {count} Sterne
```

<!-- code: tests/test_manual.c#text -->
```c
const plib_text_api_t *const texts = plib_text_get_api();
const plib_text_argument_t count = { .name = "count", .number = stars };
plib_text_t *all = NULL;
char line[64] = "";

if (texts->create(core, &all) == PLIB_OK)
{
    texts->load(all, "en", "en.txt"); /* the first one fills in what the others lack */
    texts->load(all, "de", "de.txt");
    texts->set_language(all, "de-AT"); /* finds "de" */
    texts->format(texts->get_plural(all, "stars", stars), &count, 1, line, sizeof(line));
}
```

`get_missing` lists what a translator still has to do, and `reload_changed` shows new texts
while the game runs. raylib's own font has only Latin letters: for other scripts, give the
list from `get_codepoints` to `LoadFontEx`. raylib can't join or reorder letters, as Arabic,
Hebrew and Hindi need.

### Console

`petelib_console_api.h` is a command line in the game. The key left of 1 opens it.

<!-- code: tests/test_manual.c#console -->
```c
static void give_coins(plib_console_t *const console, const int argument_count, const char *const *const arguments, void *const user)
{
    int32_t *const coins = (int32_t *)user;

    if (argument_count != 1)
    {
        plib_console_get_api()->print(console, "Usage: coins <number>");
        return;
    }

    *coins += (int32_t)TextToInteger(arguments[0]);
}
```

<!-- code: tests/test_manual.c#console use -->
```c
const plib_console_api_t *const console_api = plib_console_get_api();
plib_console_t *console = NULL;

if (console_api->create(core, &console) == PLIB_OK)
{
    console_api->register_command(console, "my_game", "coins", give_coins, &coins);
    console_api->execute(console, "coins 50"); /* or typed by the player, after the ~ key */
}
```

Call `update` before you read the game's input, and skip that input when it returns true.
Call `draw` last. `add_commands` in the settings module lets you change settings here.

### Navigation

`petelib_navigation.h` finds paths on a grid.

<!-- code: tests/test_manual.c#navigation -->
```c
const plib_navigation_api_v2_t *const navigation = plib_navigation_get_api_v2();
const plib_navigation_grid_config_t config = { .struct_size = sizeof(config), .width = 16, .height = 16, .cell_size = 1.0f };
const plib_vec3_t from = { 1.5f, 0.0f, 1.5f };
const plib_vec3_t to = { 14.5f, 0.0f, 1.5f };
plib_vec3_t points[32];
plib_navigation_path_t path = { .points = points, .capacity = 32 };
plib_navigation_grid_t *grid = NULL;

if (navigation->grid_create(core, &config, &grid) == PLIB_OK)
{
    for (int32_t z = 0; z < 12; ++z)
    {
        navigation->grid_set_blocked(grid, 8, z, true); /* a wall with a way around it */
    }

    navigation->grid_set_cost(grid, 3, 1, 5.0f); /* mud: like crossing five cells */
    navigation->grid_build_regions(grid);

    if (navigation->find_path(grid, from, to, &path) == PLIB_OK)
    {
        /* walk to points[0], then points[1] and so on, up to path.count */
    }
}
```

Call `grid_build_regions` after you change blocked cells: it makes impossible goals fail at
once. `grid_set_cost` makes mud, water or danger expensive: paths then go around it when
that is cheaper.

### Crowds

A path leads around walls, and `petelib_crowd_api.h` leads characters around each other.

<!-- code: tests/test_manual.c#crowd -->
```c
const plib_crowd_api_t *const crowd_api = plib_crowd_get_api();
const plib_crowd_config_t config = { .struct_size = sizeof(config), .max_agents = 100 }; /* .grid for walls */
const plib_crowd_agent_config_t guard_config = { .struct_size = sizeof(guard_config), .position = { 2.0f, 2.0f }, .radius = 0.4f, .max_speed = 3.0f, .acceleration = 20.0f };
plib_crowd_agent_view_t view = { .struct_size = sizeof(view) };
plib_crowd_t *crowd = NULL;
plib_crowd_agent_t guard = PLIB_CROWD_NONE;

if (crowd_api->create(core, &config, &crowd) == PLIB_OK && crowd_api->add_agent(crowd, &guard_config, &guard) == PLIB_OK)
{
    crowd_api->set_goal(crowd, guard, (plib_vec2_t){ 9.0f, 2.0f }); /* the next point of the path */
    crowd_api->update(crowd, delta_seconds);                         /* once per step */
    crowd_api->get_agent(crowd, guard, &view);                       /* draw it at view.position */
}
```

For the player, add an agent with a `max_speed` of 0, and call `set_position` every step:
the others walk around the player and never push them.

### Behavior trees

`petelib_behavior_api.h` decides what your characters do.

<!-- code: tests/test_manual.c#behavior -->
```c
typedef struct guard_s
{
    bool sees_player;
    float walked;
} guard_t;

static bool sees_player(void *const context)
{
    return ((const guard_t *)context)->sees_player;
}

static plib_behavior_status_t chase(void *const context, const float delta_seconds)
{
    (void)context;
    (void)delta_seconds;
    return PLIB_BEHAVIOR_STATUS_RUNNING;
}

static plib_behavior_status_t patrol(void *const context, const float delta_seconds)
{
    ((guard_t *)context)->walked += delta_seconds;
    return PLIB_BEHAVIOR_STATUS_RUNNING;
}
```

<!-- code: tests/test_manual.c#behavior use -->
```c
const plib_behavior_api_t *const behavior = plib_behavior_get_api();
const plib_behavior_node_config_t chase_config = { .name = "chase", .relevance = sees_player, .update = chase };
const plib_behavior_node_config_t patrol_config = { .name = "patrol", .update = patrol };
plib_behavior_graph_t *tree = NULL;
plib_behavior_agent_t *actor = NULL;
int32_t root = 0;
int32_t chase_node = 0;
int32_t patrol_node = 0;

if (behavior->tree_create(core, &tree) == PLIB_OK)
{
    behavior->tree_add_decider(tree, PLIB_BEHAVIOR_NODE_PRIORITY, NULL, &root);
    behavior->tree_add_action(tree, &chase_config, &chase_node);
    behavior->tree_add_action(tree, &patrol_config, &patrol_node);
    behavior->tree_add_child(tree, root, chase_node, 1.0f); /* the first child that applies runs */
    behavior->tree_add_child(tree, root, patrol_node, 1.0f);
    behavior->tree_set_root(tree, root);
    behavior->actor_create(core, tree, NULL, &guard, &actor); /* one per guard; they share the tree */
}

behavior->actor_tick(actor, 0.1f); /* every simulation step */
```

To see what a character is doing and why, call `draw_behavior` from
`petelib_devtools_api.h` while you draw. It shows the whole tree: what is active, what waits
for its cooldown, and what the character's style, tags or stimuli rule out.

A tree can also come from a text file, so you can change it without building the game
again (`examples/star_catcher/assets/magpie.tree` is one in use):

```text
priority
    impulse panic target=flee stimuli=grenade
    action chase cooldown=2.5
    random idle
        action patrol weight=3
        action rest limit=4

action flee
```

One node per line; what is further in belongs to the line above. The header describes all
the words. A name connects a node with its functions:

<!-- code: tests/test_manual.c#behavior file -->
```c
static const plib_behavior_binding_t bindings[] = { { .name = "chase", .relevance = sees_player, .update = chase }, { .name = "patrol", .update = patrol } };
static const char *const tag_names[] = { "awake" };
const plib_behavior_text_config_t config = { .struct_size = sizeof(config), .bindings = bindings, .binding_count = 2, .tag_names = tag_names, .tag_count = 1 };
const plib_behavior_api_t *const behavior = plib_behavior_get_api();
plib_behavior_graph_t *tree = NULL;
plib_behavior_agent_t *actor = NULL;

if (behavior->tree_load(core, "guard.tree", &config, &tree) == PLIB_OK) /* a mistake is in the log, with its line */
{
    behavior->actor_create(core, tree, NULL, &guard, &actor);
    behavior->actor_set_tags(actor, 1u << 0); /* awake */
    behavior->actor_tick(actor, 0.1f);
}
```

While you develop, load the file again when it changes:

<!-- code: tests/test_manual.c#behavior file reload -->
```c
plib_behavior_graph_t *newer = NULL;

/* A few times per second, while you develop: */
if (behavior->tree_has_changed(tree) && behavior->tree_load(core, "guard.tree", &config, &newer) == PLIB_OK)
{
    behavior->actor_set_tree(actor, newer, NULL); /* for every actor */
    behavior->tree_destroy(tree);
    tree = newer;
}
```

### Network

`petelib_net_api.h` sends and receives UDP datagrams, and `petelib_packet.h` writes and
reads their contents.

<!-- code: tests/test_manual.c#net -->
```c
const plib_net_api_t *const net = plib_net_get_api();
unsigned char packet[PLIB_PACKET_MAX_DATAGRAM];
plib_writer_t writer;
plib_net_port_t *port = NULL;
plib_net_address_t server;

plib_writer_init(&writer, packet, sizeof(packet));
plib_write_u8(&writer, 1); /* a message number of your own */
plib_write_string(&writer, "Pete", 16);

if (net->port_open(core, 0, &port) == PLIB_OK && net->resolve("127.0.0.1", 27960, &server) == PLIB_OK)
{
    net->send(port, &server, packet, (size_t)writer.size);
}
```

A `plib_reader_t` never reads past the end: check its `overflow` before you use the values.
There is no encryption and no protection against forged senders or floods. For a public
game server, use an established network library instead.

### Messages between plugins

`petelib_messages_api.h` lets one plugin tell others what happened, without knowing them.

<!-- code: tests/test_manual.c#messages types -->
```c
typedef struct player_hurt_s
{
    int32_t health;
} player_hurt_t;

static void on_player_hurt(void *const user, const plib_message_t *const message)
{
    int32_t *const shown_health = (int32_t *)user;

    if (message->size == sizeof(player_hurt_t))
    {
        *shown_health = ((const player_hurt_t *)message->data)->health;
    }
}
```

<!-- code: tests/test_manual.c#messages -->
```c
messages->subscribe(bus, "my_hud", "player.hurt", on_player_hurt, &shown_health);

const player_hurt_t hurt = { .health = 40 };

messages->send(bus, "player.hurt", &hurt, sizeof(hurt)); /* or post, from another thread */
```

In a game with a host, use `messages` from the `plib_game_host_t`: all plugins share it, and
the host delivers what was posted before each frame. Call `unsubscribe_owner` in `suspend`
and `stop`, and subscribe again in `resume`.

### Profiler

`petelib_profiler_api.h` shows where a frame's time goes.

<!-- code: tests/test_manual.c#profiler -->
```c
const plib_profiler_api_t *const profiler = plib_profiler_get_api();
const plib_devtools_panel_t corner = { .struct_size = sizeof(corner), .x = 10, .y = 10 };

profiler->begin(marks, "enemies");
update_enemies();
profiler->end(marks);

devtools->draw_profile(marks, &corner);       /* while you draw a frame */
profiler->write_trace(marks, "trace.json"); /* open it on https://ui.perfetto.dev */
```

In a game with a host, use `profiler` from the `plib_game_host_t`. In a build to ship it is
`NULL`, and the marks then do nothing, so they can stay in your code. Press F3 in
`examples/star_catcher` to see it.

### Crash reports

`petelib_crash_api.h` writes a text file when the game crashes, and on Windows also a
`.dmp` file for Visual Studio.

<!-- code: tests/test_manual.c#crash -->
```c
const plib_crash_api_t *const crash = plib_crash_get_api();
const plib_crash_config_t config = { .struct_size = sizeof(config), .folder = "manual_crashes", .application = "My Game", .version = "1.2.0" };

crash->install(core, &config);
crash->set_note("level 3, boss fight");
```

Reports stay on the player's machine. They can hold names and paths, so ask before you
send one.

### Text, math and tools

| Header | For |
|---|---|
| `petelib_ui_api.h`, `petelib_ui.h` | Text with a shadow, centered or right-aligned |
| `petelib_math.h` | Vector helpers, random floats, chances |
| `petelib_devtools_api.h`, `petelib_devtools.h` | Behavior tree viewer, profile, screenshots and test options |

## The older functions

petelib had direct functions before it had tables. They keep working in every 1.x
version, but nothing new is added to them. Use the tables in new code.

| Older header | Use instead |
|---|---|
| `petelib_aseprite.h` | `petelib_aseprite_api.h` |
| `petelib_behavior.h` (the functions) | `petelib_behavior_api.h` |
| `petelib_console.h` | `petelib_console_api.h` |
| `petelib_devtools.h` | `petelib_devtools_api.h` |
| `petelib_game_module.h` | `petelib_game.h` |
| `petelib_hot_reload.h` | `petelib_plugin.h` or `petelib_add_game` |
| `petelib_input.h` | `petelib_input_api.h` |
| `petelib_navigation_v1.h` | `petelib_navigation.h` |
| `petelib_net.h` | `petelib_net_api.h` |
| `petelib_synth.h` | `petelib_synth_api.h` |
| `petelib_ui.h` | `petelib_ui_api.h` |

[The interface rules](interface-rules.md#moving-from-navigation-version-1-to-2) explain how
to move navigation, plugins and games.

## Problems and solutions

| What you see | Why, and what to do |
|---|---|
| CMake: "Could not find a package configuration file provided by petelib" | Pass `-DCMAKE_PREFIX_PATH` with the folder that contains petelib's `CMakeLists.txt` |
| CMake: "Hot reload needs shared raylib" | Add `-DBUILD_SHARED_LIBS=ON`, or `-DPETELIB_HOT_RELOAD=OFF` |
| The code isn't swapped in after a build | Read the console: it says why a build was refused. Often `state_version` changed. |
| "a pointer is NULL, or a setting is out of range" | Usually a forgotten `struct_size` |
| A key press gets lost now and then | Something holds up a frame. Write files with `write_in_background` and `save_in_background`. |
| `plib_core_shutdown` reports memory | The log names the module that asked for it: something was not destroyed |

## Reference

The headers in `src` document every function. To make web pages from them, install
[Doxygen](https://www.doxygen.nl) and run this in petelib's folder:

```sh
doxygen docs/Doxyfile
```

Then open `build/reference/index.html`.

On Windows, `python tools/make_reference.py` in petelib's repository also makes a help file,
`build/petelib.chm`. It needs Microsoft's HTML Help Workshop.

[compatibility.md](compatibility.md) says what stays the same in later versions, and what
support you can expect.
