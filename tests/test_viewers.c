/**
 * @file test_viewers.c
 * @brief Checks what the behavior viewer, the profile and panels draw, without a window.
 *
 * The sources are included below, with raylib's drawing replaced by a list.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ase_writer.h"
#include "check.h"

static int checks_run = 0;
static int checks_failed = 0;

/* ========================================================================== */
/* The stand-in                                                               */
/* ========================================================================== */

#define MAX_TEXTS 256
#define LETTER_WIDTH 6

typedef struct drawn_text_s
{
    char text[128];
    int x;
    int y;
    Color color;
} drawn_text_t;

static drawn_text_t texts[MAX_TEXTS];
static int text_count = 0;
static Rectangle last_background;
static bool has_window = true;

static bool fake_is_window_ready(void) { return has_window; }
static int fake_get_height(void) { return 400; }
static int fake_measure(const char *const text, const int size) { return (int)strlen(text) * LETTER_WIDTH * size / 10; }

static void fake_draw_text(const char *const text, const int x, const int y, const int size, const Color color)
{
    (void)size;

    if (text[0] != '\0' && text_count < MAX_TEXTS)
    {
        drawn_text_t *const drawn = &texts[text_count];

        snprintf(drawn->text, sizeof(drawn->text), "%s", text);

        drawn->x = x;
        drawn->y = y;
        drawn->color = color;
        text_count += 1;
    }
}

static void fake_draw_rectangle(const int x, const int y, const int width, const int height, const Color color)
{
    if (color.a == 215)
    {
        last_background = (Rectangle){ (float)x, (float)y, (float)width, (float)height };
    }
}

#define IsWindowReady fake_is_window_ready
#define GetScreenHeight fake_get_height
#define MeasureText fake_measure
#define DrawText fake_draw_text
#define DrawRectangle fake_draw_rectangle

#include "../src/petelib_devtools_api.c"

/** @brief The text drawn first that begins with `start`, or NULL. */
static const drawn_text_t *find_text(const char *const start)
{
    for (int index = 0; index < text_count; ++index)
    {
        if (strncmp(texts[index].text, start, strlen(start)) == 0)
        {
            return &texts[index];
        }
    }

    return NULL;
}

/** @brief The text at the right of the line that begins with `start`; "" when there is none. */
static const char *find_right_text(const char *const start)
{
    const drawn_text_t *const left = find_text(start);

    for (int index = 0; left != NULL && index < text_count; ++index)
    {
        if (texts[index].y == left->y && texts[index].x > left->x)
        {
            return texts[index].text;
        }
    }

    return "";
}

static bool is_color(const char *const start, const Color color)
{
    const drawn_text_t *const text = find_text(start);

    return text != NULL && memcmp(&text->color, &color, sizeof(color)) == 0;
}

/* ========================================================================== */
/* The behavior tree                                                          */
/* ========================================================================== */

typedef struct guard_s
{
    bool has_target;
    int relevance_calls;
} guard_t;

static bool has_target(void *const context)
{
    guard_t *const guard = (guard_t *)context;

    guard->relevance_calls += 1;
    return guard->has_target;
}

static plib_behavior_status_t run_on(void *const context, const float delta_seconds)
{
    (void)context;
    (void)delta_seconds;
    return PLIB_BEHAVIOR_STATUS_RUNNING;
}

static void test_behavior(const plib_core_api_t *const core)
{
    const plib_behavior_api_t *const behavior = plib_behavior_get_api();
    const plib_devtools_panel_t panel = { .struct_size = sizeof(panel), .title = "guard 1", .x = 10, .y = 20 };
    const plib_behavior_node_config_t attack_config = { .name = "attack", .relevance = has_target, .update = run_on, .cooldown_seconds = 3.0f };
    const plib_behavior_node_config_t flee_config = { .name = "flee", .update = run_on, .stimulus_mask = 1u << 2 };
    const plib_behavior_node_config_t swim_config = { .name = "swim", .update = run_on, .tag_mask = 1u };
    const plib_behavior_node_config_t sing_config = { .name = "sing", .update = run_on };
    const plib_behavior_node_config_t calm_config = { .name = "calm" };
    const plib_behavior_node_config_t walk_config = { .name = "walk", .update = run_on };
    plib_behavior_node_view_t view = { .struct_size = sizeof(view) };
    plib_behavior_node_info_t info = { .struct_size = sizeof(info) };
    guard_t guard = { .has_target = true };
    plib_behavior_graph_t *tree = NULL;
    plib_behavior_profile_t *style = NULL;
    plib_behavior_agent_t *actor = NULL;
    int32_t root = 0;
    int32_t attack = 0;
    int32_t flee = 0;
    int32_t swim = 0;
    int32_t sing = 0;
    int32_t calm = 0;
    int32_t walk = 0;
    int32_t impulse = 0;

    CHECK(behavior->tree_create(core, &tree) == PLIB_OK);
    CHECK(behavior->tree_get_root(tree) == PLIB_BEHAVIOR_INVALID_NODE);
    behavior->tree_add_decider(tree, PLIB_BEHAVIOR_NODE_PRIORITY, NULL, &root);
    behavior->tree_add_action(tree, &attack_config, &attack);
    behavior->tree_add_action(tree, &flee_config, &flee);
    behavior->tree_add_action(tree, &swim_config, &swim);
    behavior->tree_add_action(tree, &sing_config, &sing);
    behavior->tree_add_decider(tree, PLIB_BEHAVIOR_NODE_SEQUENCE, &calm_config, &calm);
    behavior->tree_add_action(tree, &walk_config, &walk);
    behavior->tree_add_impulse(tree, flee, NULL, &impulse);
    behavior->tree_add_child(tree, root, impulse, 1.0f);
    behavior->tree_add_child(tree, root, attack, 1.0f);
    behavior->tree_add_child(tree, root, swim, 1.0f);
    behavior->tree_add_child(tree, root, sing, 1.0f);
    behavior->tree_add_child(tree, root, calm, 1.0f);
    behavior->tree_add_child(tree, calm, walk, 1.0f);
    behavior->tree_add_child(tree, calm, flee, 1.0f);
    behavior->tree_set_root(tree, root);
    behavior->style_create(core, NULL, &style);
    behavior->style_set(style, sing, PLIB_BEHAVIOR_STYLE_DISABLE);
    CHECK(behavior->actor_create(core, tree, style, &guard, &actor) == PLIB_OK);
    CHECK(behavior->actor_get_tree(actor) == tree && behavior->tree_get_root(tree) == root && behavior->tree_get_node_count(tree) == 8);
    CHECK(behavior->tree_get_node(tree, impulse, &info) == PLIB_OK && info.target == flee && info.child_count == 0 && info.children[0] == PLIB_BEHAVIOR_INVALID_NODE);
    CHECK(behavior->tree_get_node(tree, 8, &info) == PLIB_ERROR_INVALID_ARGUMENT);

    behavior->actor_tick(actor, 0.5f);
    behavior->actor_tick(actor, 0.5f);

    const int relevance_calls = guard.relevance_calls;

    CHECK(draw_behavior(actor, &panel) == PLIB_OK);
    CHECK(guard.relevance_calls == relevance_calls); /* looking must not run the game's code */
    CHECK(find_text("guard 1") != NULL && find_text("guard 1")->x == 15 && find_text("guard 1")->y == 25);
    CHECK(is_color("(priority)", active_color) && is_color("attack", active_color));
    CHECK(strcmp(find_right_text("attack"), "1.0 s") == 0);
    CHECK(find_text("attack")->x == find_text("(priority)")->x + 10);
    CHECK(find_text("impulse -> flee") != NULL && find_text("calm (sequence)") != NULL);
    CHECK(strcmp(find_right_text("flee"), "no stimulus") == 0 && is_color("flee", blocked_color));
    CHECK(strcmp(find_right_text("impulse -> flee"), "no stimulus") == 0 && is_color("impulse -> flee", blocked_color));
    CHECK(strcmp(find_right_text("swim"), "other tags") == 0);
    CHECK(strcmp(find_right_text("sing"), "off in this style") == 0);
    CHECK(is_color("walk", ready_color) && strcmp(find_right_text("walk"), "") == 0);
    CHECK(last_background.width == 320.0f && last_background.height == 9.0f * 15.0f + 10.0f);

    /* The target is gone: attack ends and rests, walking begins. */
    guard.has_target = false;
    behavior->actor_tick(actor, 0.25f);
    behavior->actor_set_tags(actor, 1u << 5);
    CHECK(behavior->actor_get_node_view(actor, attack, &view) == PLIB_OK && !view.is_active && view.has_run && view.cooldown_seconds_left > 2.5f && view.cooldown_seconds_left <= 3.0f);

    text_count = 0;
    draw_behavior(actor, &panel);
    CHECK(is_color("attack", ended_color) && strncmp(find_right_text("attack"), "wait ", 5) == 0);
    CHECK(is_color("walk", active_color) && is_color("calm", active_color));
    behavior->actor_tick(actor, 1.0f);

    text_count = 0;
    draw_behavior(actor, &panel);
    CHECK(is_color("attack", blocked_color));

    /* Too little room: the active node is in view. */
    const plib_devtools_panel_t small = { .struct_size = sizeof(small), .width = 100, .height = 4 * 15 + 10 };

    text_count = 0;
    CHECK(draw_behavior(actor, &small) == PLIB_OK);
    CHECK(find_text("walk") != NULL && find_text("attack") == NULL && find_text("(priority)") == NULL);
    CHECK(strcmp(find_right_text("B"), "6-8 of 8") == 0);
    CHECK(last_background.height == 70.0f);

    for (int index = 0; index < text_count; ++index)
    {
        CHECK(texts[index].x >= 5 && texts[index].x + fake_measure(texts[index].text, 10) <= 95);
    }

    /* Mistakes. */
    const plib_devtools_panel_t no_size = { .x = 1 };

    CHECK(draw_behavior(NULL, &panel) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(draw_behavior(actor, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(draw_behavior(actor, &no_size) == PLIB_ERROR_INVALID_ARGUMENT);
    has_window = false;
    CHECK(draw_behavior(actor, &panel) == PLIB_ERROR_WOULD_BLOCK);
    has_window = true;

    behavior->actor_destroy(actor);
    behavior->style_destroy(style);
    behavior->tree_destroy(tree);
}

/* ========================================================================== */
/* The profile                                                                */
/* ========================================================================== */

static void test_profile(const plib_core_api_t *const core)
{
    const plib_profiler_api_t *const api = plib_profiler_get_api();
    const plib_devtools_panel_t panel = { .struct_size = sizeof(panel) };
    plib_profiler_t *profiler = NULL;

    api->create(core, NULL, &profiler);

    for (int call = 0; call < 3; ++call)
    {
        api->begin(profiler, "enemies");
        api->begin(profiler, "a very long name that has to be cut somewhere");
        api->end(profiler);
        api->end(profiler);
    }

    api->next_frame(profiler);

    text_count = 0;
    CHECK(draw_profile(profiler, &panel) == PLIB_OK);
    CHECK(find_text("Profile") != NULL && find_text("frame") != NULL && find_text("enemies x3") != NULL);
    CHECK(find_text("frame")->y < find_text("enemies x3")->y);
    CHECK(strstr(find_right_text("enemies"), " / ") != NULL);
    CHECK(find_text("a very")->x == find_text("enemies")->x + 10 && strlen(find_text("a very")->text) < 40);
    CHECK(draw_profile(NULL, &panel) == PLIB_ERROR_INVALID_ARGUMENT);
    api->destroy(profiler);
}

/* ========================================================================== */
/* Panels                                                                     */
/* ========================================================================== */

/** @brief 16 x 16 pixels.  Slice 0 has 9-slices, slice 1 has not, slice 2 hangs over the edge. */
static void build_panel_file(buffer_t *const file)
{
    static const char *const names[] = { "window", "plain", "outside" };
    static const int bounds[][4] = { { 2, 2, 12, 10 }, { 0, 0, 8, 8 }, { 12, -4, 8, 8 } };

    write_header(file, 1, 16, 16, 32, 0);
    begin_frame(file, 100);

    for (int slice = 0; slice < 3; ++slice)
    {
        const size_t chunk = begin_chunk(file, 0x2022);

        put32(file, 1);
        put32(file, slice == 0 ? 1u : 0u);
        put32(file, 0);
        put_string(file, names[slice]);
        put32(file, 0);

        for (int side = 0; side < 4; ++side)
        {
            put32(file, (unsigned int)bounds[slice][side]);
        }

        if (slice == 0)
        {
            put32(file, 4); /* 4 left and 3 right; 2 above and 3 below */
            put32(file, 2);
            put32(file, 5);
            put32(file, 5);
        }

        end_chunk(file, chunk);
    }

    end_frame(file);
    finish_file(file);
}

static bool is_rect(const plib_aseprite_rect_t rect, const float x, const float y, const float width, const float height)
{
    return fabsf(rect.x - x) < 0.001f && fabsf(rect.y - y) < 0.001f && fabsf(rect.width - width) < 0.001f && fabsf(rect.height - height) < 0.001f;
}

static void test_panels(const plib_core_api_t *const core)
{
    const plib_aseprite_api_t *const aseprite = plib_aseprite_get_api();
    plib_aseprite_panel_t panel = { .struct_size = sizeof(panel), .area = { 100.0f, 50.0f, 80.0f, 40.0f }, .scale = 2.0f };
    plib_aseprite_panel_layout_t layout = { .struct_size = sizeof(layout) };
    plib_aseprite_document_t *document = NULL;
    buffer_t file;

    build_panel_file(&file);
    CHECK(aseprite->load_memory(core, file.data, file.size, &document) == PLIB_OK);
    free(file.data);

    panel.slice = aseprite->find_slice(document, "window");
    CHECK(aseprite->layout_panel(document, &panel, &layout) == PLIB_OK && layout.part_count == 9);
    CHECK(is_rect(layout.parts[0].source, 2, 2, 4, 2) && is_rect(layout.parts[0].target, 100, 50, 8, 4));
    CHECK(is_rect(layout.parts[4].source, 6, 4, 5, 5) && is_rect(layout.parts[4].target, 108, 54, 66, 30));
    CHECK(is_rect(layout.parts[8].source, 11, 9, 3, 3) && is_rect(layout.parts[8].target, 174, 84, 6, 6));
    CHECK(is_rect(layout.content, 108, 54, 66, 30));

    /* Too narrow for its corners: they shrink, and nothing sticks out. */
    panel.area.width = 7.0f;
    CHECK(aseprite->layout_panel(document, &panel, &layout) == PLIB_OK && layout.part_count == 6);
    CHECK(is_rect(layout.parts[0].target, 100, 50, 4, 4) && is_rect(layout.parts[1].target, 104, 50, 3, 4));
    panel.area.width = 0.0f;
    CHECK(aseprite->layout_panel(document, &panel, &layout) == PLIB_OK && layout.part_count == 0);

    /* Without 9-slices it is one part. */
    panel.area.width = 80.0f;
    panel.slice = aseprite->find_slice(document, "plain");
    CHECK(aseprite->layout_panel(document, &panel, &layout) == PLIB_OK && layout.part_count == 1);
    CHECK(is_rect(layout.parts[0].source, 0, 0, 8, 8) && is_rect(layout.parts[0].target, 100, 50, 80, 40));

    /* Never a pixel from outside the picture: that would be another frame. */
    panel.slice = aseprite->find_slice(document, "outside");
    CHECK(aseprite->layout_panel(document, &panel, &layout) == PLIB_OK && layout.part_count == 1);
    CHECK(is_rect(layout.parts[0].source, 12, 0, 4, 4) && is_rect(layout.parts[0].target, 100, 70, 40, 20));

    panel.area.width = (float)NAN;
    CHECK(aseprite->layout_panel(document, &panel, &layout) == PLIB_ERROR_INVALID_ARGUMENT && layout.part_count == 0);
    panel.area.width = 10.0f;
    panel.slice = 9;
    CHECK(aseprite->layout_panel(document, &panel, &layout) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(aseprite->layout_panel(NULL, &panel, &layout) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(plib_sprite_get_api()->draw_panel(NULL, &panel, (plib_color_t){ 255, 255, 255, 255 }) == PLIB_ERROR_INVALID_ARGUMENT);
    aseprite->destroy(document);
}

int main(void)
{
    SetTraceLogLevel(LOG_NONE);
    plib_core_init(NULL);
    test_behavior(plib_core_get_api());
    test_profile(plib_core_get_api());
    test_panels(plib_core_get_api());
    CHECK(plib_core_shutdown() == 0);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return checks_failed != 0;
}
