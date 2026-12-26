/**
 * @file test_replay.c
 * @brief Records a small game, plays it again, and checks that it is the same.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "petelib_core.h"
#include "petelib_input_api.h"
#include "petelib_os.h"
#include "petelib_replay_api.h"
#include "petelib_save_api.h"

#include "check.h"

#define PATH "petelib_test.replay"
#define STEPS 3000
#define KIND "test_game"

enum
{
    JUMP = 0,
    LEFT,
    RIGHT,
    BUTTONS
};

static int checks_run = 0;
static int checks_failed = 0;

static const plib_core_api_t *core = NULL;
static const plib_replay_api_t *api = NULL;
static const plib_input_api_t *input = NULL;

static void ignore_log(void *const user, const plib_log_level_t level, const char *const module, const char *const message)
{
    (void)user;
    (void)level;
    (void)module;
    (void)message;
}

/** @brief A game with everything that matters: presses, sticks, time steps, chance and a mouse. */
typedef struct world_s
{
    uint64_t random;
    float x[2];
    float speed[2];
    uint32_t score;
    int32_t mouse;
} world_t;

static void start_world(world_t *const world, const uint64_t seed)
{
    memset(world, 0, sizeof(*world));

    world->random = seed;
}

static void update_world(world_t *const world, plib_input_pad_t *const *const pads, const int32_t mouse, const float delta_seconds)
{
    for (int player = 0; player < 2; ++player)
    {
        world->speed[player] = world->speed[player] * 0.9f + input->get_move(pads[player]).x;
        world->x[player] += world->speed[player] * delta_seconds;

        if (input->is_pressed(pads[player], JUMP))
        {
            world->score += core->random_u32(&world->random) % 6;
        }

        input->pad_end_step(pads[player]);
    }

    world->mouse += mouse;
}

static void make_pads(plib_input_pad_t **const out_pads)
{
    static const plib_input_binding_t bindings[BUTTONS] = { { .keys = { 32 } }, { .keys = { 65 } }, { .keys = { 68 } } };
    const plib_input_config_t config = { .bindings = bindings, .button_count = BUTTONS, .left = LEFT, .right = RIGHT, .up = PLIB_INPUT_NO_BUTTON, .down = PLIB_INPUT_NO_BUTTON };

    CHECK(input->pad_create(core, &config, &out_pads[0]) == PLIB_OK && input->pad_create(core, &config, &out_pads[1]) == PLIB_OK);
}

static const plib_replay_config_t good_config = { .struct_size = sizeof(good_config), .kind = KIND, .version = 3, .pad_count = 2, .extra_size = sizeof(int32_t), .seed = 0x123456789ABCDEFull };

static void test_round_trip(void)
{
    plib_input_pad_t *pads[2] = { NULL, NULL };
    plib_replay_t *replay = NULL;
    plib_replay_info_t info = { .struct_size = sizeof(info) };
    uint64_t players = 5; /* what the "players" do */
    double seconds = 0.0;
    int32_t different = 0;
    world_t world;
    world_t again;

    make_pads(pads);
    start_world(&world, good_config.seed);
    CHECK(api->create(core, &good_config, &replay) == PLIB_OK);

    for (int step_index = 0; step_index < STEPS; ++step_index)
    {
        plib_replay_step_t step = { .struct_size = sizeof(step), .delta_seconds = 0.001f + (float)(core->random_u32(&players) % 100) * 0.0003f };
        const int32_t mouse = (int32_t)(core->random_u32(&players) % 9) - 4;

        for (int player = 0; player < 2; ++player)
        {
            const uint32_t roll = core->random_u32(&players);
            const plib_input_sample_t sample = { .struct_size = sizeof(sample), .down = roll % (1u << BUTTONS), .from_pad = roll % 2, .stick = { (roll % 7 == 0) ? (float)(roll % 1000) / 1000.0f : 0.0f, -0.25f } };

            CHECK(input->pad_apply(pads[player], &sample) == PLIB_OK);

            step.samples[player].struct_size = sizeof(step.samples[player]);
            CHECK(input->pad_get_sample(pads[player], &step.samples[player]) == PLIB_OK);
        }

        step.check = api->hash(&world, sizeof(world), 0);
        step.extra = &mouse;
        seconds += (double)step.delta_seconds;
        CHECK(api->add_step(replay, &step) == PLIB_OK);
        update_world(&world, pads, mouse, step.delta_seconds);
    }

    CHECK(world.score > 100);
    CHECK(api->save(replay, PATH) == PLIB_OK);
    api->destroy(replay);
    input->pad_destroy(pads[0]);
    input->pad_destroy(pads[1]);

    /* Later, from the file. */
    CHECK(api->load(core, PATH, KIND, 3, &replay) == PLIB_OK);
    CHECK(api->get_info(replay, &info) == PLIB_OK && info.version == 3 && info.pad_count == 2 && info.extra_size == 4 && info.seed == good_config.seed && info.step_count == STEPS && fabs(info.seconds - seconds) < 0.0001);
    make_pads(pads);
    start_world(&again, info.seed);

    plib_replay_step_t step = { .struct_size = sizeof(step) };
    int32_t step_count = 0;

    while (api->get_step(replay, step_count, &step) == PLIB_OK)
    {
        int32_t mouse = 0;

        different += step.check != api->hash(&again, sizeof(again), 0);
        memcpy(&mouse, step.extra, sizeof(mouse));
        input->pad_apply(pads[0], &step.samples[0]);
        input->pad_apply(pads[1], &step.samples[1]);
        update_world(&again, pads, mouse, step.delta_seconds);

        step_count += 1;
    }

    CHECK(step_count == STEPS && different == 0);
    CHECK(memcmp(&world, &again, sizeof(world)) == 0);
    CHECK(step.samples[0].down == 0 && step.extra == NULL); /* after the end nobody holds a button */

    /* A step can be added to one that was loaded. */
    CHECK(api->add_step(replay, &step) == PLIB_OK && api->get_info(replay, &info) == PLIB_OK && info.step_count == STEPS + 1);
    api->destroy(replay);
    input->pad_destroy(pads[0]);
    input->pad_destroy(pads[1]);

    CHECK(api->load(core, PATH, KIND, 4, &replay) == PLIB_ERROR_VERSION_MISMATCH && replay == NULL);
    CHECK(api->load(core, PATH, "other_game", 3, &replay) == PLIB_ERROR_UNSUPPORTED);
    CHECK(plib_save_get_api()->remove(PATH) == PLIB_OK);
    CHECK(api->load(core, PATH, KIND, 3, &replay) == PLIB_ERROR_NOT_FOUND);
}

static void put_number(unsigned char *const bytes, const uint32_t value)
{
    for (int index = 0; index < 4; ++index)
    {
        bytes[index] = (unsigned char)(value >> (8 * index));
    }
}

/** @brief A file with a right checksum but wrong contents must not get through. */
static void test_made_up_files(void)
{
    static const struct
    {
        uint32_t format;
        uint32_t pads;
        uint32_t extra;
        uint32_t steps;
        size_t size;
        plib_result_t result;
    } files[] = {
        { 1, 1, 0, 0, 24, PLIB_OK },
        { 1, 1, 0, 1, 48, PLIB_OK },
        { 2, 1, 0, 0, 24, PLIB_ERROR_UNSUPPORTED },
        { 1, 0, 0, 0, 24, PLIB_ERROR_CORRUPT_DATA },
        { 1, 5, 0, 0, 24, PLIB_ERROR_CORRUPT_DATA },
        { 1, 0xFFFFFFFFu, 0, 0, 24, PLIB_ERROR_CORRUPT_DATA },
        { 1, 1, 1025, 0, 24, PLIB_ERROR_CORRUPT_DATA },
        { 1, 1, 0xFFFFFFFFu, 0, 24, PLIB_ERROR_CORRUPT_DATA },
        { 1, 1, 0, 1, 24, PLIB_ERROR_CORRUPT_DATA },
        { 1, 1, 0, 1, 47, PLIB_ERROR_CORRUPT_DATA },
        { 1, 1, 0, 0xFFFFFFFFu, 24, PLIB_ERROR_CORRUPT_DATA },
        { 1, 1, 0, 0xAAAAAAABu, 32, PLIB_ERROR_CORRUPT_DATA }, /* 24 times this ends in 8, in 32 bits */
        { 1, 1, 0, 0, 23, PLIB_ERROR_CORRUPT_DATA },
        { 1, 1, 0, 0, 0, PLIB_ERROR_CORRUPT_DATA },
    };

    for (size_t index = 0; index < sizeof(files) / sizeof(files[0]); ++index)
    {
        unsigned char bytes[64] = { 0 };
        const plib_save_write_t save = { .struct_size = sizeof(save), .path = PATH, .kind = KIND, .version = 1, .data = bytes, .size = files[index].size };
        plib_replay_t *replay = NULL;

        put_number(bytes, files[index].format);
        put_number(bytes + 4, files[index].pads);
        put_number(bytes + 8, files[index].extra);
        put_number(bytes + 12, files[index].steps);
        CHECK(plib_save_get_api()->write(core, &save) == PLIB_OK);
        CHECK(api->load(core, PATH, KIND, 1, &replay) == files[index].result);
        CHECK((replay != NULL) == (files[index].result == PLIB_OK));
        api->destroy(replay);
    }

    plib_save_get_api()->remove(PATH);
}

static void test_mistakes(void)
{
    plib_replay_config_t config = good_config;
    plib_replay_step_t step = { .struct_size = sizeof(step), .delta_seconds = 0.1f };
    plib_replay_t *replay = NULL;
    plib_input_sample_t sample = { .struct_size = sizeof(sample) };

    config.kind = "a kind that is too long";
    CHECK(api->create(core, &config, &replay) == PLIB_ERROR_INVALID_ARGUMENT && replay == NULL);
    config = good_config;
    config.pad_count = 5;
    CHECK(api->create(core, &config, &replay) == PLIB_ERROR_INVALID_ARGUMENT);
    config = good_config;
    config.extra_size = -1;
    CHECK(api->create(core, &config, &replay) == PLIB_ERROR_INVALID_ARGUMENT);
    config = good_config;
    config.struct_size = 0;
    CHECK(api->create(core, &config, &replay) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->create(core, NULL, &replay) == PLIB_ERROR_INVALID_ARGUMENT);

    config = good_config;
    config.max_steps = 2;
    CHECK(api->create(core, &config, &replay) == PLIB_OK);
    CHECK(api->save(replay, PATH) == PLIB_OK); /* empty, but fine */
    CHECK(api->get_step(replay, 0, &step) == PLIB_ERROR_NOT_FOUND && step.delta_seconds == 0.0f);
    CHECK(api->get_step(replay, -1, &step) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->get_step(NULL, 0, &step) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->get_step(replay, 0, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    step.delta_seconds = NAN;
    CHECK(api->add_step(replay, &step) == PLIB_ERROR_INVALID_ARGUMENT);
    step.delta_seconds = 0.1f;
    CHECK(api->add_step(replay, &step) == PLIB_OK && api->add_step(replay, &step) == PLIB_OK);
    CHECK(api->add_step(replay, &step) == PLIB_ERROR_CAPACITY);
    CHECK(api->add_step(NULL, &step) == PLIB_ERROR_INVALID_ARGUMENT && api->add_step(replay, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->save(NULL, PATH) == PLIB_ERROR_INVALID_ARGUMENT && api->save(replay, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->get_info(NULL, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->load(core, NULL, KIND, 1, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    api->destroy(replay);
    api->destroy(NULL);
    plib_save_get_api()->remove(PATH);

    CHECK(input->pad_get_sample(NULL, &sample) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->hash("ab", 2, 0) == api->hash("b", 1, api->hash("a", 1, 0)) && api->hash("ab", 2, 0) != api->hash("ba", 2, 0));
    CHECK(api->hash(NULL, 5, 0) == api->hash("", 0, 0));
}

int main(void)
{
    const plib_core_config_t core_config = { .struct_size = sizeof(core_config), .log = ignore_log };

    plib_core_init(&core_config);

    core = plib_core_get_api();
    api = plib_replay_get_api();
    input = plib_input_get_api();

    test_round_trip();
    test_made_up_files();
    test_mistakes();
    CHECK(plib_core_shutdown() == 0);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return checks_failed != 0;
}
