/**
 * @file test_modules.c
 * @brief Uses every built-in module through its plugin table, the way another plugin would.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ase_writer.h"
#include "check.h"
#include "petelib.h"
#include "petelib_devtools_api.h"

static int checks_run = 0;
static int checks_failed = 0;

static plib_plugin_registry_t registry;
static const plib_core_api_t *core = NULL;

/** @brief Allocations left before the test's allocator says no; negative for no limit. */
static int allocations_left = -1;

static void *limited_allocate(void *const user, const size_t size)
{
    (void)user;

    if (allocations_left == 0)
    {
        return NULL;
    }

    allocations_left -= allocations_left > 0;
    return malloc(size);
}

static void limited_release(void *const user, void *const memory)
{
    (void)user;
    free(memory);
}

static void silent_log(void *const user, const plib_log_level_t level, const char *const module, const char *const message)
{
    (void)level;
    (void)module;
    (void)message;

    *(int *)user += 1;
}

static size_t get_blocks(void)
{
    plib_core_memory_stats_t stats;

    plib_core_get_memory_stats(&stats, NULL);
    return stats.blocks;
}

/* ========================================================================== */
/* Behavior                                                                   */
/* ========================================================================== */

static int first_updates = 0;
static int second_updates = 0;

static plib_behavior_status_t update_first(void *const context, const float delta_seconds)
{
    (void)context;
    (void)delta_seconds;

    first_updates += 1;
    return PLIB_BEHAVIOR_STATUS_RUNNING;
}

static plib_behavior_status_t update_second(void *const context, const float delta_seconds)
{
    (void)delta_seconds;

    second_updates += *(int *)context;
    return PLIB_BEHAVIOR_STATUS_RUNNING;
}

static bool is_relevant(void *const context)
{
    return context != NULL;
}

static void test_behavior(void)
{
    const plib_behavior_api_t *const behavior = (const plib_behavior_api_t *)plib_plugin_find_api(&registry, PLIB_BEHAVIOR_API_NAME, 1, 0);
    plib_behavior_graph_t *tree = NULL;
    plib_behavior_profile_t *base = NULL;
    plib_behavior_profile_t *style = NULL;
    plib_behavior_agent_t *actor = NULL;
    char name[] = "walk"; /* changed below: the tree must have a copy */
    plib_behavior_node_config_t config = { .name = name, .relevance = is_relevant, .update = update_first };
    int32_t root = -1;
    int32_t walk = -1;
    int32_t extra = -1;
    int32_t path[8];
    int step = 1;

    CHECK(behavior->tree_create(core, &tree) == PLIB_OK);
    CHECK(behavior->tree_add_decider(tree, PLIB_BEHAVIOR_NODE_PRIORITY, NULL, &root) == PLIB_OK);
    CHECK(behavior->tree_add_action(tree, &config, &walk) == PLIB_OK);
    CHECK(behavior->tree_add_child(tree, root, walk, 1.0f) == PLIB_OK);
    CHECK(behavior->tree_add_child(tree, walk, root, 1.0f) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(behavior->tree_add_child(tree, root, 99, 1.0f) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(behavior->tree_set_root(tree, root) == PLIB_OK);
    CHECK(behavior->tree_set_root(tree, -1) == PLIB_ERROR_INVALID_ARGUMENT);

    name[0] = 'X';
    CHECK(strcmp(behavior->tree_get_node_name(tree, walk), "walk") == 0);
    CHECK(strcmp(behavior->tree_get_node_name(tree, root), "?") == 0);

    config.name = NULL;
    CHECK(behavior->tree_add_action(tree, &config, &extra) == PLIB_ERROR_INVALID_ARGUMENT && extra == PLIB_BEHAVIOR_INVALID_NODE);
    config.name = "a name that is much too long for a behavior node";
    CHECK(behavior->tree_add_action(tree, &config, &extra) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(behavior->tree_add_action(tree, NULL, &extra) == PLIB_ERROR_INVALID_ARGUMENT);

    CHECK(behavior->style_create(core, NULL, &base) == PLIB_OK);
    CHECK(behavior->style_create(core, base, &style) == PLIB_OK);
    CHECK(behavior->actor_create(core, tree, style, &step, &actor) == PLIB_OK);
    CHECK(behavior->actor_tick(actor, 0.1f) == PLIB_BEHAVIOR_STATUS_RUNNING && first_updates == 1);
    CHECK(behavior->actor_is_node_active(actor, walk));
    CHECK(behavior->actor_get_active_path(actor, path, 8) == 2 && path[0] == root && path[1] == walk);

    /* As after a reload: incomplete lists change nothing, a complete one everything. */
    const plib_behavior_binding_t wrong_name[] = { { .name = "run", .relevance = is_relevant, .update = update_second } };
    const plib_behavior_binding_t incomplete[] = { { .name = "walk", .update = update_second } };
    const plib_behavior_binding_t complete[] = { { .name = "run" }, { .name = "walk", .relevance = is_relevant, .update = update_second } };

    CHECK(behavior->tree_bind(tree, wrong_name, 1) == PLIB_ERROR_NOT_FOUND);
    CHECK(behavior->tree_bind(tree, incomplete, 1) == PLIB_ERROR_NOT_FOUND);
    behavior->actor_tick(actor, 0.1f);
    CHECK(first_updates == 2 && second_updates == 0);
    CHECK(behavior->tree_bind(tree, complete, 2) == PLIB_OK);
    step = 10;
    behavior->actor_tick(actor, 0.1f);
    CHECK(first_updates == 2 && second_updates == 10 && behavior->actor_is_node_active(actor, walk));

    CHECK(behavior->actor_post_stimulus(actor, 3, 1.0f) == PLIB_OK && behavior->actor_has_stimulus(actor, 3));
    CHECK(behavior->actor_post_stimulus(actor, 99, 1.0f) == PLIB_ERROR_INVALID_ARGUMENT);

    /* The parent style counts too. */
    CHECK(behavior->style_set(base, walk, PLIB_BEHAVIOR_STYLE_DISABLE) == PLIB_OK);
    behavior->actor_stop(actor);
    behavior->actor_tick(actor, 0.1f);
    CHECK(second_updates == 10);

    /* A full tree. */
    config.name = "fill";

    plib_result_t result = PLIB_OK;

    for (int index = 0; index < PLIB_BEHAVIOR_MAX_NODES && result == PLIB_OK; ++index)
    {
        result = behavior->tree_add_action(tree, &config, &extra);
    }

    CHECK(result == PLIB_ERROR_CAPACITY);

    behavior->actor_destroy(actor);
    behavior->style_destroy(style);
    behavior->style_destroy(base);
    behavior->tree_destroy(tree);
    CHECK(behavior->tree_create(NULL, &tree) == PLIB_ERROR_INVALID_ARGUMENT && tree == NULL);
    CHECK(behavior->actor_tick(NULL, 0.1f) == PLIB_BEHAVIOR_STATUS_FAILED);
}

/* ========================================================================== */
/* Input                                                                      */
/* ========================================================================== */

/** @brief Notes what is asked for, and knows some German. */
static const char *get_german_name(void *const user, const char *const id)
{
    char *const asked = (char *)user;

    strcat(asked, id);
    strcat(asked, ",");
    return (strcmp(id, "space") == 0) ? "Leertaste" : (strcmp(id, "or") == 0) ? "oder" : (strcmp(id, "keypad") == 0) ? "Ziffernblock" : (strcmp(id, "pad_rt") == 0) ? "R\xC3\xBC" "ck" : NULL;
}

static void test_input(void)
{
    const plib_input_api_t *const input = (const plib_input_api_t *)plib_plugin_find_api(&registry, PLIB_INPUT_API_NAME, 1, 0);
    const plib_input_binding_t bindings[2] = { { .keys = { KEY_A } }, { .keys = { KEY_D } } };
    plib_input_config_t config = { .bindings = bindings, .button_count = 2, .left = 0, .right = 1, .up = PLIB_INPUT_NO_BUTTON, .down = PLIB_INPUT_NO_BUTTON, .gamepad_mask = 1u };
    plib_input_sample_t sample = { .struct_size = sizeof(sample), .down = 2u };
    plib_input_binding_t binding = { .keys = { KEY_W } };
    plib_input_pad_t *first = NULL;
    plib_input_pad_t *second = NULL;

    CHECK(input->pad_create(core, &config, &first) == PLIB_OK);
    config.gamepad_mask = 2u;
    CHECK(input->pad_create(core, &config, &second) == PLIB_OK);

    CHECK(input->pad_apply(first, &sample) == PLIB_OK);
    CHECK(input->is_pressed(first, 1) && input->is_held(first, 1) && input->get_move(first).x == 1.0f);
    CHECK(!input->is_held(second, 1) && input->get_move(second).x == 0.0f);
    input->pad_end_step(first);
    CHECK(!input->is_pressed(first, 1) && input->is_held(first, 1) && !input->is_using_gamepad(first));

    sample.from_pad = 2u;
    CHECK(input->pad_apply(second, &sample) == PLIB_OK && input->is_using_gamepad(second));

    /* Rebinding changes one player's pad only. */
    CHECK(input->pad_set_binding(first, 0, &binding) == PLIB_OK);
    CHECK(input->pad_get_binding(first, 0, &binding) == PLIB_OK && binding.keys[0] == KEY_W);
    CHECK(input->pad_get_binding(second, 0, &binding) == PLIB_OK && binding.keys[0] == KEY_A);
    CHECK(input->pad_set_binding(first, 2, &binding) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(input->pad_get_binding(first, -1, &binding) == PLIB_ERROR_INVALID_ARGUMENT && binding.keys[0] == 0);

    sample.struct_size = 0;
    CHECK(input->pad_apply(first, &sample) == PLIB_ERROR_INVALID_ARGUMENT);
    config.button_count = PLIB_INPUT_MAX_BUTTONS + 1;
    input->pad_destroy(second);
    CHECK(input->pad_create(core, &config, &second) == PLIB_ERROR_INVALID_ARGUMENT && second == NULL);
    CHECK(!input->is_held(NULL, 0));
    input->pad_destroy(first);
    input->pad_destroy(NULL);

    /* Bindings as text, for settings files and menus. */
    const plib_input_binding_t full = { .keys = { KEY_SPACE, KEY_W }, .pad_buttons = { GAMEPAD_BUTTON_RIGHT_FACE_DOWN }, .pad_axis = GAMEPAD_AXIS_RIGHT_TRIGGER, .pad_axis_threshold = 0.5f };
    static const char *const damaged[] = { "key:", "key:9999", "key:-1", "pad:0", "axis:5", "axis:5:2", "axis:5:nan", "hello", "key:65x", "key:65 key:66 key:67 key:68 key:69" };
    char text[PLIB_INPUT_MAX_BINDING_TEXT];

    CHECK(input->format_binding(&full, text, sizeof(text)) == PLIB_OK && strcmp(text, "key:32 key:87 pad:7 axis:5:0.5") == 0);
    CHECK(input->parse_binding(text, &binding) == PLIB_OK && memcmp(&binding, &full, sizeof(full)) == 0);
    CHECK(input->describe_binding(&full, text, sizeof(text)) == PLIB_OK && strcmp(text, "Space or W or Pad A or Pad RT") == 0);

    /* In the player's language; what the game doesn't name stays English. */
    const plib_input_binding_t others = { .keys = { KEY_KP_5, KEY_LEFT_SHIFT, KEY_F5, KEY_MENU }, .pad_buttons = { GAMEPAD_BUTTON_LEFT_THUMB } };
    char asked[256] = "";

    CHECK(input->describe_binding_with(&full, get_german_name, asked, text, sizeof(text)) == PLIB_OK && strcmp(text, "Leertaste oder W oder Pad A oder R\xC3\xBC" "ck") == 0);
    CHECK(strcmp(asked, "or,space,pad_a,pad_rt,") == 0);

    asked[0] = '\0';

    CHECK(input->describe_binding_with(&others, get_german_name, asked, text, sizeof(text)) == PLIB_OK && strncmp(text, "Ziffernblock 5 oder Left Shift oder F5 oder Key ", 48) == 0);
    CHECK(strcmp(asked, "or,keypad,left_shift,key,pad_left_stick,") == 0);
    CHECK(input->describe_binding_with(&full, NULL, NULL, text, sizeof(text)) == PLIB_OK && strcmp(text, "Space or W or Pad A or Pad RT") == 0);
    CHECK(input->describe_binding_with(&full, get_german_name, asked, text, 12) == PLIB_ERROR_CAPACITY && text[0] == '\0');
    CHECK(input->describe_binding_with(NULL, get_german_name, asked, text, sizeof(text)) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(input->format_binding(&full, text, 8) == PLIB_ERROR_CAPACITY && text[0] == '\0');
    CHECK(input->parse_binding("", &binding) == PLIB_OK && binding.keys[0] == 0);

    for (size_t index = 0; index < sizeof(damaged) / sizeof(damaged[0]); ++index)
    {
        CHECK(input->parse_binding(damaged[index], &binding) == PLIB_ERROR_CORRUPT_DATA && binding.keys[0] == 0);
    }
}

/* ========================================================================== */
/* Console, network, synthesizer, tools                                       */
/* ========================================================================== */

static void count_call(plib_console_t *const console, const int count, const char *const *const arguments, void *const user)
{
    (void)console;
    (void)arguments;

    *(int *)user += count + 1;
}

static void test_console(void)
{
    const plib_console_api_t *const api = (const plib_console_api_t *)plib_plugin_find_api(&registry, PLIB_CONSOLE_API_NAME, 1, 0);
    plib_console_t *console = NULL;
    int calls = 0;

    CHECK(api->create(core, &console) == PLIB_OK && !api->is_open(console));
    CHECK(api->register_command(console, "game", "count", count_call, &calls) == PLIB_OK);
    CHECK(api->register_command(console, "other", "count", count_call, &calls) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->execute(console, "count one two") == PLIB_OK && calls == 3);
    CHECK(api->execute(console, "missing") == PLIB_ERROR_NOT_FOUND);
    CHECK(api->unregister_owner(console, "game") == 1);
    CHECK(api->unregister_command(console, "count") == PLIB_ERROR_NOT_FOUND);
    api->set_open(console, true);
    CHECK(api->is_open(console));
    api->print(console, "text");
    api->destroy(console);
    api->destroy(NULL);
}

static void test_net(void)
{
    const plib_net_api_t *const net = (const plib_net_api_t *)plib_plugin_find_api(&registry, PLIB_NET_API_NAME, 1, 0);
    plib_net_port_t *port = NULL;
    plib_net_port_t *taken = NULL;
    plib_net_address_t address;
    plib_net_address_t from;
    char text[32];
    char received[16] = "";
    size_t size = 99;

    CHECK(net->resolve("127.0.0.1:39417", 0, &address) == PLIB_OK && address.port == 39417);
    CHECK(net->format_address(&address, text, sizeof(text)) == PLIB_OK && strcmp(text, "127.0.0.1:39417") == 0);
    CHECK(net->format_address(&address, text, 5) == PLIB_ERROR_CAPACITY && text[0] == '\0');
    CHECK(net->resolve("127.0.0.1:99999999", 0, &address) == PLIB_ERROR_NOT_FOUND);

    CHECK(net->port_open(core, 39417, &port) == PLIB_OK);
    CHECK(net->port_open(core, 39417, &taken) == PLIB_ERROR_PLATFORM && taken == NULL);
    CHECK(net->receive(port, &from, received, sizeof(received), &size) == PLIB_ERROR_WOULD_BLOCK && size == 0);
    CHECK(net->resolve("127.0.0.1:39417", 0, &address) == PLIB_OK);
    CHECK(net->send(port, &address, "hello", 6) == PLIB_OK);

    plib_result_t result = PLIB_ERROR_WOULD_BLOCK;

    for (int attempt = 0; attempt < 100 && result == PLIB_ERROR_WOULD_BLOCK; ++attempt)
    {
        plib_net_sleep_seconds(0.01);

        result = net->receive(port, &from, received, sizeof(received), &size);
    }

    CHECK(result == PLIB_OK && size == 6 && strcmp(received, "hello") == 0 && from.port == 39417);
    CHECK(net->send(port, &address, "", 0) == PLIB_ERROR_INVALID_ARGUMENT);
    net->port_close(port);
    net->port_close(NULL);
}

static void test_synth(void)
{
    const plib_synth_api_t *const synth = (const plib_synth_api_t *)plib_plugin_find_api(&registry, PLIB_SYNTH_API_NAME, 1, 0);
    const plib_synth_voice_t voice = { .oscillator = PLIB_SYNTH_OSCILLATOR_SINE, .frequency_start = 440.0f, .duration = 0.1f, .volume = 5.0f };
    uint32_t noise = 1;
    plib_synth_render_t render = { .struct_size = sizeof(render), .voice = &voice, .sample_rate = 8000, .noise = &noise };
    float samples[400] = { 0.0f };
    int16_t converted[400];
    int loudest = 0;

    CHECK(synth->render_voice(samples, 400, &render) == PLIB_OK);
    CHECK(synth->convert_to_16_bit(samples, 400, converted) == PLIB_OK);

    for (int index = 0; index < 400; ++index)
    {
        loudest = (converted[index] > loudest) ? converted[index] : loudest;
    }

    CHECK(loudest > 25000 && loudest <= 32000); /* limited, not wrapped around */
    CHECK(synth->get_noise(&noise) != 0.0f && synth->get_noise(NULL) == 0.0f);
    render.noise = NULL;
    CHECK(synth->render_voice(samples, 400, &render) == PLIB_ERROR_INVALID_ARGUMENT);
}

static void test_tools(void)
{
    const plib_devtools_api_t *const tools = (const plib_devtools_api_t *)plib_plugin_find_api(&registry, PLIB_DEVTOOLS_API_NAME, 1, 0);
    const plib_ui_api_t *const ui = (const plib_ui_api_t *)plib_plugin_find_api(&registry, PLIB_UI_API_NAME, 1, 0);
    char game[] = "game";
    char option[] = "--capture";
    char folder[] = "pictures";
    char *arguments[] = { game, option, folder };
    char out_folder[32];
    plib_devtools_args_t parsed;

    CHECK(tools->parse_arguments(3, arguments, NULL, out_folder, sizeof(out_folder), &parsed) == PLIB_OK);
    CHECK(parsed.mode == PLIB_DEVTOOLS_MODE_CAPTURE && strcmp(out_folder, "pictures") == 0);
    CHECK(tools->parse_arguments(3, arguments, NULL, out_folder, 4, &parsed) == PLIB_ERROR_CAPACITY && out_folder[0] == '\0');

    const unsigned char pixels[8] = { 255, 0, 0, 255, 0, 255, 0, 255 };

    CHECK(tools->save_png(pixels, 2, 1, ".", "petelib_test_modules") == PLIB_OK);

    Image image = LoadImage("./petelib_test_modules.png");

    CHECK(image.width == 2 && image.height == 1);
    UnloadImage(image);
    remove("./petelib_test_modules.png");

    CHECK(tools->save_png(NULL, 2, 1, ".", "x") == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(tools->save_screenshot(".", "x") == PLIB_ERROR_WOULD_BLOCK); /* no window */
    CHECK(ui->draw_text(NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(ui->measure_text(NULL, 20) == 0);
}

/* ========================================================================== */
/* Aseprite                                                                   */
/* ========================================================================== */

static void test_aseprite(void)
{
    const plib_aseprite_api_t *const aseprite = (const plib_aseprite_api_t *)plib_plugin_find_api(&registry, PLIB_ASEPRITE_API_NAME, 1, 0);
    const plib_animation_api_t *const animation = (const plib_animation_api_t *)plib_plugin_find_api(&registry, PLIB_ANIMATION_API_NAME, 1, 0);
    const plib_sprite_api_t *const sprites = (const plib_sprite_api_t *)plib_plugin_find_api(&registry, PLIB_SPRITE_API_NAME, 1, 0);
    plib_aseprite_document_t *document = NULL;
    plib_sprite_t *sprite = NULL;
    plib_aseprite_info_t info = { .struct_size = sizeof(info) };
    plib_aseprite_tag_info_t tag_info = { .struct_size = sizeof(tag_info) };
    plib_aseprite_anim_t player = { 0 };
    buffer_t file;

    build_rgba_doc(&file);

    const size_t blocks = get_blocks();

    CHECK(aseprite->load_memory(core, file.data, file.size, &document) == PLIB_OK);
    CHECK(aseprite->get_info(document, &info) == PLIB_OK && info.width > 0 && info.frame_count > 0 && info.tag_count > 0);
    CHECK(aseprite->get_tag(document, 0, &tag_info) == PLIB_OK && aseprite->find_tag(document, tag_info.name) == 0);
    CHECK(aseprite->get_tag(document, info.tag_count, &tag_info) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(aseprite->find_tag(document, "no such tag") == -1 && aseprite->find_layer(document, NULL) == -1);
    CHECK(aseprite->get_frame_duration_ms(document, 0) > 0 && aseprite->get_frame_duration_ms(document, 999) == 0);

    const size_t needed = (size_t)info.width * (size_t)info.height * 4;
    unsigned char *const pixels = (unsigned char *)malloc(needed);

    CHECK(aseprite->render_frame(document, 0, pixels, needed) == PLIB_OK);
    CHECK(aseprite->render_frame(document, 0, pixels, needed - 1) == PLIB_ERROR_CAPACITY);
    CHECK(aseprite->render_frame(document, -1, pixels, needed) == PLIB_ERROR_INVALID_ARGUMENT);
    free(pixels);

    CHECK(animation->play(&player, document, 0) == PLIB_OK && player.frame >= 0);
    CHECK(animation->update(&player, document, 0.01f) == PLIB_OK);
    CHECK(animation->play_if_changed(&player, document, 0) == PLIB_OK);
    CHECK(animation->get_progress(&player, document) >= 0.0f);
    CHECK(animation->play(&player, document, 99) == PLIB_ERROR_INVALID_ARGUMENT);

    /* Without a window there are no textures.  The document is gone either way. */
    CHECK(sprites->sprite_create(core, document, &sprite) == PLIB_ERROR_WOULD_BLOCK && sprite == NULL);
    CHECK(get_blocks() == blocks);
    CHECK(sprites->get_document(NULL) == NULL);

    CHECK(aseprite->load_file(core, "no such file.ase", &document) == PLIB_ERROR_NOT_FOUND && document == NULL);
    CHECK(aseprite->load_memory(core, file.data, 40, &document) != PLIB_OK && document == NULL);
    CHECK(aseprite->load_memory(core, "not an image", 12, &document) == PLIB_ERROR_CORRUPT_DATA);

    /* Out of memory at every step along the way. */
    int needed_allocations = 0;
    plib_result_t result = PLIB_ERROR_OUT_OF_MEMORY;

    while (result == PLIB_ERROR_OUT_OF_MEMORY && needed_allocations < 1000)
    {
        allocations_left = needed_allocations;
        result = aseprite->load_memory(core, file.data, file.size, &document);
        allocations_left = -1;

        CHECK(result == PLIB_OK || (document == NULL && get_blocks() == blocks));
        needed_allocations += 1;
    }

    CHECK(result == PLIB_OK && needed_allocations > 5);
    aseprite->destroy(document);
    aseprite->destroy(NULL);
    CHECK(get_blocks() == blocks);
    free(file.data);
}

static void test_random_streams(void)
{
    uint64_t first = 42;
    uint64_t second = 42;
    bool is_same = true;
    bool is_inside = true;
    int hits = 0;

    for (int index = 0; index < 10000; ++index)
    {
        const float value = plib_random_float_range_from(&first, 2.0f, 5.0f);

        is_same = is_same && value == plib_random_float_range_from(&second, 2.0f, 5.0f);
        is_inside = is_inside && value >= 2.0f && value <= 5.0f;
        hits += plib_random_chance_from(&first, 0.25f);
        plib_random_chance_from(&second, 0.25f);
        is_inside = is_inside && plib_random_chance_from(&first, 1.0f) && !plib_random_chance_from(&second, 0.0f);
    }

    CHECK(is_same && is_inside);
    CHECK(hits > 2300 && hits < 2700);
}

int main(void)
{
    int log_lines = 0;
    const plib_core_config_t config = {
        .struct_size = sizeof(config),
        .user = &log_lines,
        .allocate = limited_allocate,
        .release = limited_release,
        .log = silent_log,
    };

    SetTraceLogLevel(LOG_NONE);
    CHECK(plib_core_init(&config) == PLIB_OK);

    core = plib_core_get_api();
    plib_plugin_registry_init(&registry, NULL, NULL, 0);
    CHECK(plib_builtin_add_all(&registry));
    CHECK(!plib_builtin_add_all(&registry)); /* the names are taken */
    CHECK(plib_plugin_start_all(&registry));
    CHECK(registry.started_count == 23);

    const size_t blocks = get_blocks();

    test_behavior();
    test_input();
    test_console();
    test_net();
    test_synth();
    test_tools();
    test_aseprite();
    test_random_streams();
    CHECK(get_blocks() == blocks);
    CHECK(log_lines > 0);

    plib_plugin_stop_all(&registry);
    CHECK(plib_core_shutdown() == 0);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
