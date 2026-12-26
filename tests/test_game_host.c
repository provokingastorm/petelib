/**
 * @file test_game_host.c
 * @brief Runs the real game host with real game libraries and a stand-in for the window.
 *
 * The host's source is included below, with the raylib calls that need a
 * display replaced.  Each check is a script that runs once per frame, from the
 * stand-in for WindowShouldClose.
 */

#include <stdio.h>
#include <string.h>

#include "petelib.h"
#include "game_plugin.h"

#include "check.h"

static int checks_run = 0;
static int checks_failed = 0;

/* ========================================================================== */
/* The stand-in                                                               */
/* ========================================================================== */

#define FAKE_FRAME_SECONDS 0.25f
#define MAX_PATH_LENGTH 400

typedef bool (*frame_script_fn)(void); /**< true closes the window */

static frame_script_fn script = NULL;
static char folder[MAX_PATH_LENGTH];
static char title[PLIB_GAME_MAX_TITLE];
static bool has_window = false;
static bool has_sound = false;
static bool is_window_refused = false;
static int opened = 0;
static int closed = 0;
static int resized = 0;
static int calls_without_window = 0;

static bool fake_is_window_ready(void) { return has_window; }
static bool fake_is_audio_ready(void) { return has_sound; }
static void fake_init_audio(void) { has_sound = true; }
static void fake_close_audio(void) { has_sound = false; }
static bool fake_should_close(void) { return script(); }
static float fake_frame_time(void) { return FAKE_FRAME_SECONDS; }
static void fake_wait(const double seconds) { (void)seconds; }
static const char *fake_folder(void) { return folder; }
static void need_window(void) { calls_without_window += !has_window; }
static void fake_set_number(const int value) { (void)value; need_window(); }
static void fake_set_flags(const unsigned int flags) { (void)flags; }

static void fake_init_window(const int width, const int height, const char *const text)
{
    (void)width;
    (void)height;
    snprintf(title, sizeof(title), "%s", text);

    has_window = !is_window_refused;
    opened += has_window;
}

static void fake_close_window(void)
{
    need_window();

    has_window = false;
    closed += 1;
}

static void fake_set_size(const int width, const int height)
{
    (void)width;
    (void)height;
    need_window();

    resized += 1;
}

static void fake_set_title(const char *const text)
{
    need_window();
    snprintf(title, sizeof(title), "%s", text);
}

#define IsWindowReady fake_is_window_ready
#define IsAudioDeviceReady fake_is_audio_ready
#define InitAudioDevice fake_init_audio
#define CloseAudioDevice fake_close_audio
#define WindowShouldClose fake_should_close
#define GetFrameTime fake_frame_time
#define WaitTime fake_wait
#define GetApplicationDirectory fake_folder
#define SetTargetFPS fake_set_number
#define SetExitKey fake_set_number
#define SetConfigFlags fake_set_flags
#define InitWindow fake_init_window
#define CloseWindow fake_close_window
#define SetWindowSize fake_set_size
#define SetWindowTitle fake_set_title
#define PollInputEvents need_window
#define PLIB_GAME_MODULE_FILE "petelib_game_live" PLIB_RELOAD_EXTENSION
#define main game_host_main

#include "../src/petelib_game_host.c"

#undef main

/* ========================================================================== */
/* Scripts                                                                    */
/* ========================================================================== */

#define GIVE_UP_SECONDS 20.0
#define SETTLE_SECONDS 0.02
#define FILE_TIME_SECONDS 0.05

static game_record_t record;
static int stage = 0;
static int seen_frames = 0;
static double give_up = 0.0;

static bool build_variant(const int variant)
{
    char from[MAX_PATH_LENGTH + 64];
    char to[MAX_PATH_LENGTH + 64];
    int size = 0;

    snprintf(from, sizeof(from), "%spetelib_game_%d%s", folder, variant, PLIB_RELOAD_EXTENSION);
    snprintf(to, sizeof(to), "%s%s", folder, PLIB_GAME_MODULE_FILE);

    /* Changes are noticed by the file's time, and Windows may give two quick writes the same one. */
    plib_net_sleep_seconds(FILE_TIME_SECONDS);

    unsigned char *const bytes = LoadFileData(from, &size);
    const bool is_written = bytes != NULL && SaveFileData(to, bytes, size);

    UnloadFileData(bytes);
    return is_written;
}

static plib_plugin_t *find_game(void)
{
    return plib_plugin_find(&registry, PLIB_GAME_PLUGIN_NAME);
}

/** @brief Goes to the next stage, with a new build in place. */
static void rebuild(const int variant)
{
    find_game()->module.settle_seconds = SETTLE_SECONDS;
    CHECK(build_variant(variant));
    stage += 1;
}

/** @brief Runs a host from start to end. */
static int run(const int variant, const frame_script_fn new_script)
{
    char name[] = "game";
    char *arguments[] = { name, (char *)(void *)&record, NULL };

    memset(&record, 0, sizeof(record));

    script = new_script;
    stage = 0;
    opened = 0;
    closed = 0;
    resized = 0;
    calls_without_window = 0;
    give_up = plib_net_time_seconds() + GIVE_UP_SECONDS;

    CHECK(build_variant(variant));

    const int exit_code = game_host_main(2, arguments);

    CHECK(!has_window && !has_sound);
    CHECK(calls_without_window == 0);

    if (plib_net_time_seconds() >= give_up)
    {
        printf("gave up at stage %d: %s\n", stage, plib_plugin_get_error(&registry));
        checks_failed += 1;
    }

    plib_core_memory_stats_t stats;

    plib_core_get_memory_stats(&stats, NULL);
    CHECK(stats.blocks == 0);
    return exit_code;
}

/** @brief The game goes on through a good and a bad build, then quits by itself. */
static bool keep_state_script(void)
{
    const plib_plugin_t *const game = find_game();
    const game_state_t *const state = (const game_state_t *)game->context.state;

    if (stage == 0 && state->frames >= 5)
    {
        CHECK(record.build == GAME_FIRST && record.act_build == GAME_FIRST);
        CHECK(strcmp(title, "first") == 0);
        seen_frames = state->frames;
        rebuild(GAME_SECOND);
    }
    else if (stage == 1 && record.build == GAME_SECOND)
    {
        /* Problem 19: same game, same window, new code everywhere. */
        CHECK(state->frames > seen_frames);
        CHECK(record.act_build == GAME_SECOND && state->node_enters == 1);
        CHECK(state->node_seconds == (float)state->frames * FAKE_FRAME_SECONDS);
        CHECK(record.starts == 1 && record.stops == 0 && record.suspends == 1 && record.resumes == 1);
        CHECK(opened == 1 && closed == 0 && resized == 0 && strcmp(title, "second") == 0);
        rebuild(GAME_RESUME_FAILS);
    }
    else if (stage == 2 && record.suspends == 2)
    {
        CHECK(record.build == GAME_SECOND && state->frames > seen_frames);
        CHECK(game->reload_count == 1 && !game->is_suspended);
        CHECK(record.resumes == 3);
        stage = 3;
        record.should_quit = true;
    }

    return plib_net_time_seconds() > give_up;
}

static void test_keep_state(void)
{
    CHECK(run(GAME_FIRST, keep_state_script) == GAME_EXIT_CODE);
    CHECK(stage == 3);
    CHECK(record.starts == 1 && record.stops == 1);
    CHECK(opened == 1 && closed == 1);
}

/** @brief The older games: they start over, in the same window. */
static bool old_game_script(void)
{
    const plib_plugin_t *const game = find_game();

    if (stage == 0 && record.build == GAME_OLD_FIRST)
    {
        rebuild(GAME_OLD_SECOND);
    }
    else if (stage == 1 && record.build == GAME_OLD_SECOND)
    {
        /* Another state size is fine. */
        CHECK(record.starts == 2 && record.stops == 1);
        CHECK(game->context.state_size == sizeof(old_game_state_t) + 64);
        rebuild(GAME_OLD_INIT_FAILS);
    }
    else if (stage == 2 && record.starts == 3)
    {
        /* Its init failed, so the one before it started over. */
        CHECK(record.stops == 2 && record.build == GAME_OLD_SECOND && game->reload_count == 1);
        record.refuse_all = true;
        rebuild(GAME_OLD_FIRST);
    }
    else if (stage == 3 && game->is_suspended)
    {
        /* Nothing can run: the host waits for a build that can. */
        CHECK(record.starts == 3 && record.stops == 3);
        record.refuse_all = false;
        rebuild(GAME_OLD_FIRST);
    }
    else if (stage == 4 && record.build == GAME_OLD_FIRST)
    {
        CHECK(record.starts == 4 && !game->is_suspended);
        stage = 5;
        record.should_quit = true;
    }

    return plib_net_time_seconds() > give_up;
}

static void test_old_game(void)
{
    CHECK(run(GAME_OLD_FIRST, old_game_script) == GAME_EXIT_CODE);
    CHECK(stage == 5);
    CHECK(record.starts == 4 && record.stops == 4);
    CHECK(opened == 1 && closed == 1);
}

/** @brief The player closes the window while a new build is settling. */
static bool close_while_settling_script(void)
{
    if (stage == 0 && record.build != 0)
    {
        find_game()->module.settle_seconds = 1000.0;
        CHECK(build_variant(GAME_OLD_SECOND));
        stage = 1;
    }

    return (stage == 1 && find_game()->module.is_change_pending) || plib_net_time_seconds() > give_up;
}

/** @brief The player closes the window while no build can run. */
static bool close_while_suspended_script(void)
{
    if (stage == 0 && record.build != 0)
    {
        record.refuse_all = true;
        rebuild(GAME_OLD_SECOND);
    }

    return find_game()->is_suspended || plib_net_time_seconds() > give_up;
}

static void test_shut_down_once(void)
{
    /* Problem 20. */
    CHECK(run(GAME_OLD_FIRST, close_while_settling_script) == 0);
    CHECK(stage == 1 && record.starts == 1 && record.stops == 1);

    CHECK(run(GAME_OLD_FIRST, close_while_suspended_script) == 0);
    CHECK(stage == 1 && record.starts == 1 && record.stops == 1);
}

static void test_failed_start(void)
{
    CHECK(run(GAME_OLD_INIT_FAILS, close_while_settling_script) == 1);
    CHECK(record.starts == 0 && record.stops == 0 && opened == 1 && closed == 1);

    is_window_refused = true;
    CHECK(run(GAME_OLD_FIRST, close_while_settling_script) == 1);
    CHECK(record.starts == 0 && record.stops == 0 && closed == 0);
    is_window_refused = false;
}

int main(const int argc, char **const argv)
{
    char path[MAX_PATH_LENGTH + 64];

    if (argc < 2)
    {
        printf("usage: petelib_test_game_host <folder with the petelib_game_ libraries>\n");
        return 1;
    }

    SetTraceLogLevel(LOG_NONE);
    snprintf(folder, sizeof(folder), "%s/", argv[1]);

    test_keep_state();
    test_old_game();
    test_shut_down_once();
    test_failed_start();

    snprintf(path, sizeof(path), "%s%s", folder, PLIB_GAME_MODULE_FILE);
    remove(path);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
