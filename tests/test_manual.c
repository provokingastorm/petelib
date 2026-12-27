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
#include "petelib_crowd_api.h"
#include "petelib_devtools_api.h"
#include "petelib_jobs_api.h"
#include "petelib_messages_api.h"
#include "petelib_net_api.h"
#include "petelib_os.h"
#include "petelib_profiler_api.h"
#include "petelib_replay_api.h"
#include "petelib_text_api.h"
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

/* [archive types] */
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
/* [/archive types] */

static void test_archive(void)
{
    const player_t player = { .name = "Ann", .lives = 3, .position = { 1.5f, 2.0f }, .scores = { 10, 20 }, .score_count = 2 };

    /* [archive file] */
    const plib_archive_api_t *const archives = plib_archive_get_api();
    const plib_archive_config_t config = { .struct_size = sizeof(config), .format = PLIB_ARCHIVE_JSON };
    player_t loaded = { 0 };

    archives->write_file(core, &config, "player.json", &player_type, &player);

    if (archives->read_file(core, &config, "player.json", &player_type, &loaded) != PLIB_OK)
    {
        /* The log says what was wrong with the file.  Don't use `loaded`. */
    }
    /* [/archive file] */

    CHECK(strcmp(loaded.name, "Ann") == 0 && loaded.lives == 3 && loaded.score_count == 2 && loaded.scores[1] == 20);
    remove("player.json");

    const char *const path = "manual_archive.sav";

    /* [archive save] */
    plib_archive_t *archive = NULL;
    plib_save_write_t save = { .struct_size = sizeof(save), .path = path, .kind = "my_game", .version = 1 };

    archives->create_writer(core, NULL, &archive); /* no config: binary */
    visit_player(archives, archive, "player", (void *)&player);

    if (archives->finish(archive, &save.data, &save.size) == PLIB_OK)
    {
        plib_save_get_api()->write(core, &save);
    }

    archives->destroy(archive);
    /* [/archive save] */

    plib_save_data_t data = { .struct_size = sizeof(data) };

    CHECK(plib_save_get_api()->read(core, path, "my_game", &data) == PLIB_OK);
    CHECK(archives->create_reader(core, NULL, data.data, data.size, &archive) == PLIB_OK);
    memset(&loaded, 0, sizeof(loaded));
    CHECK(visit_player(archives, archive, "player", &loaded) == PLIB_OK && loaded.lives == 3);
    archives->destroy(archive);
    plib_save_get_api()->release(core, &data);
    CHECK(plib_save_get_api()->remove(path) == PLIB_OK);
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

        navigation->grid_set_cost(grid, 3, 1, 5.0f); /* mud: like crossing five cells */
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

static void test_crowd(void)
{
    const float delta_seconds = 0.1f;

    /* [crowd] */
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
    /* [/crowd] */

    CHECK(view.position.x > 2.0f && !view.is_at_goal);
    crowd_api->destroy(crowd);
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

static void test_behavior_file(void)
{
    static const char text[] = "priority\n    action chase\n    action patrol tags=awake\n";
    guard_t guard = { false, 0.0f };

    CHECK(plib_os_write_file("guard.tree", text, sizeof(text) - 1) == PLIB_OK);

    /* [behavior file] */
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
    /* [/behavior file] */

    CHECK(guard.walked > 0.0f);

    /* [behavior file reload] */
    plib_behavior_graph_t *newer = NULL;

    /* A few times per second, while you develop: */
    if (behavior->tree_has_changed(tree) && behavior->tree_load(core, "guard.tree", &config, &newer) == PLIB_OK)
    {
        behavior->actor_set_tree(actor, newer, NULL); /* for every actor */
        behavior->tree_destroy(tree);
        tree = newer;
    }
    /* [/behavior file reload] */

    CHECK(tree != NULL && newer == NULL);
    behavior->actor_destroy(actor);
    behavior->tree_destroy(tree);
    CHECK(remove("guard.tree") == 0);
}

typedef struct world_s
{
    uint64_t random;
    float x;
} world_t;

static void start_world(world_t *const world, const uint64_t seed)
{
    memset(world, 0, sizeof(*world));

    world->random = seed;
}

static void update_world(world_t *const world, const plib_input_pad_t *const pad, const float delta_seconds)
{
    world->x += plib_input_get_api()->get_move(pad).x * delta_seconds;
}

static void test_replay(void)
{
    const plib_input_api_t *const input = plib_input_get_api();
    const plib_input_binding_t bindings[] = { { .keys = { KEY_D } } };
    const plib_input_config_t pad_config = { .bindings = bindings, .button_count = 1, .left = PLIB_INPUT_NO_BUTTON, .right = 0, .up = PLIB_INPUT_NO_BUTTON, .down = PLIB_INPUT_NO_BUTTON };
    const plib_input_sample_t held = { .struct_size = sizeof(held), .down = 1 };
    const float delta_seconds = 0.1f;
    plib_input_pad_t *pad = NULL;
    world_t world;

    start_world(&world, 1234);
    CHECK(input->pad_create(core, &pad_config, &pad) == PLIB_OK);
    input->pad_apply(pad, &held);

    /* [replay record] */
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
    /* [/replay record] */

    const float recorded_x = world.x;
    bool is_same = true;

    /* [replay play] */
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
    /* [/replay play] */

    CHECK(is_same && world.x == recorded_x && world.x > 0.0f);
    replays->destroy(replay);
    input->pad_destroy(pad);
    plib_save_get_api()->remove("last_round.replay");
}

static void test_text(void)
{
    static const char english[] = "menu.play = Play\nstars.one = {count} star\nstars.other = {count} stars\n";
    static const char german[] = "menu.play = Spielen\nstars.one = {count} Stern\nstars.other = {count} Sterne\n";
    const int32_t stars = 3;

    CHECK(plib_os_write_file("en.txt", english, sizeof(english) - 1) == PLIB_OK && plib_os_write_file("de.txt", german, sizeof(german) - 1) == PLIB_OK);

    /* [text] */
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
    /* [/text] */

    CHECK(strcmp(line, "3 Sterne") == 0 && strcmp(texts->get(all, "menu.play"), "Spielen") == 0);
    texts->destroy(all);
    CHECK(remove("en.txt") == 0 && remove("de.txt") == 0);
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
    test_archive();
    test_jobs();
    test_audio();
    test_assets();
    test_console();
    test_navigation();
    test_crowd();
    test_behavior();
    test_behavior_file();
    test_replay();
    test_text();
    test_net();
    test_messages();
    test_profiler();
    test_crash();

    jobs->destroy(pool);
    CHECK(plib_core_shutdown() == 0); /* nothing leaked */
    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return checks_failed != 0;
}
