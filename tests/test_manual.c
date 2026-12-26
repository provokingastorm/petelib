/**
 * @file test_manual.c
 * @brief The code shown in docs/manual.md, so that it always compiles and works.
 *
 * tools/check_docs.py compares the parts between the marks with the manual.  After a change
 * here, run it with --update.
 */

#include <stdio.h>
#include <string.h>

#include "raylib.h"
#include "petelib.h"
#include "petelib_assets_api.h"
#include "petelib_audio_api.h"
#include "petelib_behavior_api.h"
#include "petelib_console_api.h"
#include "petelib_crash_api.h"
#include "petelib_devtools_api.h"
#include "petelib_jobs_api.h"
#include "petelib_messages_api.h"
#include "petelib_net_api.h"
#include "petelib_profiler_api.h"
#include "petelib_save_api.h"
#include "petelib_settings_api.h"
#include "petelib_synth_api.h"

#include "check.h"

static int checks_run = 0;
static int checks_failed = 0;

static const plib_core_api_t *core = NULL;
static const plib_jobs_api_t *jobs = NULL;
static plib_jobs_t *pool = NULL;

static void test_settings(void)
{
    /* [settings] */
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
    /* [/settings] */

    jobs->wait_for_owner(pool, PLIB_SETTINGS_API_NAME);
    CHECK(settings_api->reset(settings, NULL) == PLIB_OK && settings_api->get_number(settings, "audio.music") > 0.79);
    CHECK(settings_api->load(settings, "settings.txt") == PLIB_OK && settings_api->get_number(settings, "audio.music") == 0.5);
    settings_api->destroy(settings);
    remove("settings.txt");
}

/* [save types] */
#define SAVE_VERSION 2

typedef struct progress_s
{
    int32_t level;
    int32_t coins; /* new in version 2 */
} progress_t;
/* [/save types] */

static void test_save(void)
{
    const char *const path = "manual.sav";

    /* [save write] */
    const plib_save_api_t *const save_api = plib_save_get_api();
    const progress_t progress = { .level = 3, .coins = 120 };
    const plib_save_write_t save = { .struct_size = sizeof(save), .path = path, .kind = "my_game", .version = SAVE_VERSION, .data = &progress, .size = sizeof(progress) };

    save_api->write_in_background(core, &save, jobs, pool);
    /* [/save write] */

    jobs->wait_for_owner(pool, PLIB_SAVE_API_NAME);

    /* [save read] */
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
    /* [/save read] */

    CHECK(restored.level == 3 && restored.coins == 120);
    CHECK(save_api->remove(path) == PLIB_OK);
}

/* [jobs] */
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
/* [/jobs] */

static void test_jobs(void)
{
    static float input[4097];
    static float output[4096];

    for (int index = 0; index < 4097; ++index)
    {
        input[index] = (float)index;
    }

    /* [jobs run] */
    blur_t blur = { .input = input, .output = output };

    jobs->run_parallel(pool, 4096, 256, blur_range, &blur); /* returns when all of it is done */
    /* [/jobs run] */

    CHECK(output[0] == 0.5f && output[4095] == 4095.5f);
}

static void test_audio(void)
{
    enum
    {
        GROUP_MUSIC = 1,
        GROUP_EFFECTS
    };
    static float buffer[4800];
    static int16_t samples[4800];

    /* [audio] */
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
    /* [/audio] */

    float mixed[512] = { 0.0f };
    float loudest = 0.0f;

    audio->mix(mixer, mixed, 256);

    for (int index = 0; index < 512; ++index)
    {
        loudest = (mixed[index] > loudest) ? mixed[index] : loudest;
    }

    CHECK(loudest > 0.05f);
    audio->destroy(mixer);
}

static void test_assets(void)
{
    const char *const folder = ".";
    const bool is_development = false;
    FILE *const file = fopen("manual_level.txt", "wb");
    bool is_level_seen = false;

    CHECK(file != NULL && fputs("walls", file) >= 0);

    if (file != NULL)
    {
        fclose(file);
    }

    /* [assets] */
    const plib_assets_api_t *const assets_api = plib_assets_get_api();
    const plib_assets_config_t config = { .struct_size = sizeof(config), .pool = pool, .folder = folder, .is_watching = is_development };
    plib_assets_t *assets = NULL;
    plib_asset_t level = PLIB_ASSETS_NONE;

    if (assets_api->create(core, &config, &assets) == PLIB_OK)
    {
        assets_api->request(assets, PLIB_ASSET_FILE, "manual_level.txt", &level);
    }
    /* [/assets] */

    for (int frame = 0; frame < 2000 && !is_level_seen; ++frame)
    {
        /* [assets frame] */
        assets_api->update(assets, 0.002f); /* once per frame; spends about 2 ms */

        if (assets_api->get_state(assets, level) == PLIB_ASSET_READY)
        {
            size_t size = 0;
            const char *const text = (const char *)assets_api->get_file(assets, level, &size);

            is_level_seen = size == 5 && strcmp(text, "walls") == 0;
        }
        /* [/assets frame] */

        plib_net_sleep_seconds(0.001);
    }

    CHECK(is_level_seen);
    assets_api->destroy(assets);
    remove("manual_level.txt");
}

/* [console] */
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
/* [/console] */

static void test_console(void)
{
    int32_t coins = 0;

    /* [console use] */
    const plib_console_api_t *const console_api = plib_console_get_api();
    plib_console_t *console = NULL;

    if (console_api->create(core, &console) == PLIB_OK)
    {
        console_api->register_command(console, "my_game", "coins", give_coins, &coins);
        console_api->execute(console, "coins 50"); /* or typed by the player, after the ~ key */
    }
    /* [/console use] */

    CHECK(coins == 50);
    console_api->destroy(console);
}

static void test_navigation(void)
{
    /* [navigation] */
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

        navigation->grid_build_regions(grid);

        if (navigation->find_path(grid, from, to, &path) == PLIB_OK)
        {
            /* walk to points[0], then points[1] and so on, up to path.count */
        }
    }
    /* [/navigation] */

    CHECK(path.is_complete && path.count >= 2);
    navigation->grid_destroy(grid);
}

/* [behavior] */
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
/* [/behavior] */

static void test_behavior(void)
{
    guard_t guard = { 0 };

    /* [behavior use] */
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
    /* [/behavior use] */

    CHECK(guard.walked > 0.09f && behavior->actor_is_node_active(actor, patrol_node));
    guard.sees_player = true;
    behavior->actor_tick(actor, 0.1f);
    CHECK(behavior->actor_is_node_active(actor, chase_node));
    behavior->actor_destroy(actor);
    behavior->tree_destroy(tree);
}

static void test_net(void)
{
    /* [net] */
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
    /* [/net] */

    CHECK(port != NULL && writer.size == 6);
    net->port_close(port);
}

/* [messages types] */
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
/* [/messages types] */

static void test_messages(void)
{
    const plib_messages_api_t *const messages = plib_messages_get_api();
    plib_messages_t *bus = NULL;
    int32_t shown_health = 100;

    CHECK(messages->create(core, NULL, &bus) == PLIB_OK);

    /* [messages] */
    messages->subscribe(bus, "my_hud", "player.hurt", on_player_hurt, &shown_health);

    const player_hurt_t hurt = { .health = 40 };

    messages->send(bus, "player.hurt", &hurt, sizeof(hurt)); /* or post, from another thread */
    /* [/messages] */

    CHECK(shown_health == 40);
    messages->destroy(bus);
}

static void update_enemies(void)
{
}

static void test_profiler(void)
{
    const plib_devtools_api_t *const devtools = plib_devtools_get_api();
    plib_profiler_t *marks = NULL;

    CHECK(plib_profiler_get_api()->create(core, NULL, &marks) == PLIB_OK);

    /* [profiler] */
    const plib_profiler_api_t *const profiler = plib_profiler_get_api();
    const plib_devtools_panel_t corner = { .struct_size = sizeof(corner), .x = 10, .y = 10 };

    profiler->begin(marks, "enemies");
    update_enemies();
    profiler->end(marks);

    devtools->draw_profile(marks, &corner);       /* while you draw a frame */
    profiler->write_trace(marks, "trace.json"); /* open it on https://ui.perfetto.dev */
    /* [/profiler] */

    CHECK(remove("trace.json") == 0);
    profiler->destroy(marks);
}

static void test_crash(void)
{
    /* [crash] */
    const plib_crash_api_t *const crash = plib_crash_get_api();
    const plib_crash_config_t config = { .struct_size = sizeof(config), .folder = "manual_crashes", .application = "My Game", .version = "1.2.0" };

    crash->install(core, &config);
    crash->set_note("level 3, boss fight");
    /* [/crash] */

    char path[512];

    CHECK(crash->write_report("a test", path, sizeof(path)) == PLIB_OK);
    crash->uninstall();
    remove(path);
}

int main(void)
{
    /* [core] */
    plib_core_init(NULL); /* the game host does this for you */
    core = plib_core_get_api();
    jobs = plib_jobs_get_api();

    if (jobs->create(core, NULL, &pool) != PLIB_OK)
    {
        core->log(PLIB_LOG_ERROR, "my_game", "no job system");
        return 1;
    }
    /* [/core] */

    test_settings();
    test_save();
    test_jobs();
    test_audio();
    test_assets();
    test_console();
    test_navigation();
    test_behavior();
    test_net();
    test_messages();
    test_profiler();
    test_crash();

    jobs->destroy(pool);
    CHECK(plib_core_shutdown() == 0); /* nothing leaked */
    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return checks_failed != 0;
}
