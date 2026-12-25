/**
 * @file aseprite_mercia_demo.c
 * @brief A playable Mercia driven by petelib_aseprite.
 *
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_aseprite_mercia_demo.
 *
 * Both of Mercia's Wargroove sprites are loaded straight from their .ase
 * files and every animation comes from the files' tags:
 *
 * @verbatim
 * Battle view (battle_mercia.ase, side on)
 *   Left / Right   run (Shift: angry run)       C   cycle sword/crown/no sword
 *   X              attack                        H   get hit
 *   K              die (R or any action revives)
 * Map view (map_mercia.ase, top down)
 *   Arrows / WASD  run, run_up, run_down         G   groove
 *   H, K, R        hit, die, revive  (X reports the missing attack tag)
 * Both
 *   Tab            switch view                   Q / E  preview any tag
 *   P              pause      [ ]  slower / faster
 * @endverbatim
 *
 * Gamepad: d-pad or stick to move, A attack, Y groove / emote, B outfit,
 * LB / RB preview tags, RT sprint, Start switches view.
 *
 * Assets: pass the folder holding the .ase files as the first argument.  The
 * default is the Wargroove install path baked in by CMake (PLIB_MERCIA_DIR).
 * Each .ase may have a Wargroove .meta beside it giving the pivot (feet).
 *
 * `--capture DIR` plays a scripted session with fixed time steps, saves
 * screenshots into DIR and exits; it needs no input and is how the demo is
 * checked on a build machine.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"

#include "petelib_aseprite.h"
#include "petelib_devtools.h"
#include "petelib_input.h"
#include "petelib_ui.h"

#ifndef PLIB_MERCIA_DIR
#define PLIB_MERCIA_DIR "C:/Users/curly/Home/Projects/ai_pixel_art/strategy_game/units/commanders/mercia"
#endif

#define SCREEN_WIDTH 1280
#define SCREEN_HEIGHT 720
#define BATTLE_SCALE 3.0f
#define MAP_SCALE 3.0f
#define BATTLE_GROUND_Y 600.0f
#define RUN_SPEED 260.0f
#define SPRINT_SPEED 420.0f
#define MAP_SPEED 220.0f
#define CAPTURE_STEP (1.0f / 60.0f)

/* --- Input ---------------------------------------------------------------- */

enum
{
    BUTTON_LEFT = 0,
    BUTTON_RIGHT,
    BUTTON_UP,
    BUTTON_DOWN,
    BUTTON_ATTACK,
    BUTTON_HIT,
    BUTTON_DIE,
    BUTTON_REVIVE,
    BUTTON_GROOVE,
    BUTTON_OUTFIT,
    BUTTON_SPRINT,
    BUTTON_PREV_TAG,
    BUTTON_NEXT_TAG,
    BUTTON_SWITCH_VIEW,
    BUTTON_PAUSE,
    BUTTON_SLOWER,
    BUTTON_FASTER,
    BUTTON_COUNT
};

static const plib_input_binding_t bindings[BUTTON_COUNT] =
{
    [BUTTON_LEFT] = { .keys = { KEY_LEFT, KEY_A }, .pad_buttons = { GAMEPAD_BUTTON_LEFT_FACE_LEFT } },
    [BUTTON_RIGHT] = { .keys = { KEY_RIGHT, KEY_D }, .pad_buttons = { GAMEPAD_BUTTON_LEFT_FACE_RIGHT } },
    [BUTTON_UP] = { .keys = { KEY_UP, KEY_W }, .pad_buttons = { GAMEPAD_BUTTON_LEFT_FACE_UP } },
    [BUTTON_DOWN] = { .keys = { KEY_DOWN, KEY_S }, .pad_buttons = { GAMEPAD_BUTTON_LEFT_FACE_DOWN } },
    [BUTTON_ATTACK] = { .keys = { KEY_X, KEY_J }, .pad_buttons = { GAMEPAD_BUTTON_RIGHT_FACE_DOWN } },
    [BUTTON_HIT] = { .keys = { KEY_H } },
    [BUTTON_DIE] = { .keys = { KEY_K } },
    [BUTTON_REVIVE] = { .keys = { KEY_R }, .pad_buttons = { GAMEPAD_BUTTON_MIDDLE_LEFT } },
    [BUTTON_GROOVE] = { .keys = { KEY_G }, .pad_buttons = { GAMEPAD_BUTTON_RIGHT_FACE_UP } },
    [BUTTON_OUTFIT] = { .keys = { KEY_C }, .pad_buttons = { GAMEPAD_BUTTON_RIGHT_FACE_RIGHT } },
    [BUTTON_SPRINT] = { .keys = { KEY_LEFT_SHIFT, KEY_RIGHT_SHIFT },
                        .pad_buttons = { GAMEPAD_BUTTON_RIGHT_TRIGGER_2 },
                        .pad_axis = GAMEPAD_AXIS_RIGHT_TRIGGER, .pad_axis_threshold = 0.5f },
    [BUTTON_PREV_TAG] = { .keys = { KEY_Q }, .pad_buttons = { GAMEPAD_BUTTON_LEFT_TRIGGER_1 } },
    [BUTTON_NEXT_TAG] = { .keys = { KEY_E }, .pad_buttons = { GAMEPAD_BUTTON_RIGHT_TRIGGER_1 } },
    [BUTTON_SWITCH_VIEW] = { .keys = { KEY_TAB }, .pad_buttons = { GAMEPAD_BUTTON_MIDDLE_RIGHT } },
    [BUTTON_PAUSE] = { .keys = { KEY_P } },
    [BUTTON_SLOWER] = { .keys = { KEY_LEFT_BRACKET, KEY_MINUS } },
    [BUTTON_FASTER] = { .keys = { KEY_RIGHT_BRACKET, KEY_EQUAL } },
};

static const plib_input_config_t input_config =
{
    .bindings = bindings,
    .button_count = BUTTON_COUNT,
    .left = BUTTON_LEFT,
    .right = BUTTON_RIGHT,
    .up = BUTTON_UP,
    .down = BUTTON_DOWN,
    .stick_deadzone = 0.25f,
    .stick_menu_threshold = 0.6f,
};

/* --- Mercia --------------------------------------------------------------- */

typedef enum view_e
{
    VIEW_BATTLE = 0,
    VIEW_MAP,
    VIEW_COUNT
} view_t;

typedef enum action_e
{
    ACTION_NONE = 0, /* idle or running: driven by movement            */
    ACTION_ONE_SHOT, /**< attack, hit, groove: back to idle when done */
    ACTION_DEAD,     /**< death played once, holds the last frame */
    ACTION_PREVIEW   /**< any tag from the browser, loops until you move */
} action_t;

typedef enum outfit_e
{
    OUTFIT_SWORD = 0,
    OUTFIT_CROWN,
    OUTFIT_NO_SWORD,
    OUTFIT_COUNT
} outfit_t;

static const char *const outfit_names[OUTFIT_COUNT] = { "sword", "crown", "no sword" };

typedef struct body_s
{
    plib_aseprite_sprite_t sprite;
    Vector2 pivot; /**< canvas pixels under the feet */
    float scale;
    bool loaded;
    char error[1100];
} body_t;

typedef struct game_s
{
    body_t bodies[VIEW_COUNT];
    view_t view;
    action_t action;
    outfit_t outfit;
    plib_aseprite_anim_t anim;
    Vector2 position[VIEW_COUNT];
    bool facing_left;
    bool paused;
    float speed;
    int preview_tag;
    char status[128];
    float status_time;
    plib_input_t input;
} game_t;

/** @brief Reads pivotX / pivotY from a Wargroove .meta file next to the .ase. */
static Vector2 read_pivot(const char *const ase_path, const plib_aseprite_t *const doc)
{
    Vector2 pivot = { (float)doc->width * 0.5f, (float)doc->height };
    char meta_path[1100];
    snprintf(meta_path, sizeof(meta_path), "%s.meta", ase_path);

    if (!FileExists(meta_path))
    {
        return pivot;
    }

    char *const text = LoadFileText(meta_path);

    if (text == NULL)
    {
        return pivot;
    }

    const char *const x = strstr(text, "pivotX:");
    const char *const y = strstr(text, "pivotY:");

    if (x != NULL)
    {
        pivot.x = (float)atof(x + 7);
    }

    if (y != NULL)
    {
        pivot.y = (float)atof(y + 7);
    }

    UnloadFileText(text);
    return pivot;
}

static void load_body(body_t *const body, const char *const folder, const char *const file,
                      const float scale)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", folder, file);

    body->scale = scale;
    body->loaded = plib_aseprite_sprite_load(&body->sprite, path);

    if (!body->loaded)
    {
        snprintf(body->error, sizeof(body->error), "Could not load %s", path);
        return;
    }

    body->pivot = read_pivot(path, &body->sprite.doc);
}

static body_t *current_body(game_t *const game)
{
    return &game->bodies[game->view];
}

static const plib_aseprite_t *current_doc(game_t *const game)
{
    return &current_body(game)->sprite.doc;
}

static void set_status(game_t *const game, const char *const text)
{
    snprintf(game->status, sizeof(game->status), "%s", text);

    game->status_time = 2.0f;
}

/** @brief Finds `name`, falling back to `fallback` (the outfit-less variant). */
static int tag_or(const plib_aseprite_t *const doc, const char *const name,
                  const char *const fallback)
{
    const int tag = plib_aseprite_find_tag(doc, name);
    return tag != PLIB_ASEPRITE_NO_TAG ? tag : plib_aseprite_find_tag(doc, fallback);
}

static int idle_tag(game_t *const game)
{
    const plib_aseprite_t *const doc = current_doc(game);

    if (game->view == VIEW_BATTLE)
    {
        static const char *const names[OUTFIT_COUNT] = { "idle", "idle_crown", "idle_nosword" };
        return tag_or(doc, names[game->outfit], "idle");
    }

    return plib_aseprite_find_tag(doc, "idle");
}

static int run_tag(game_t *const game, const Vector2 move, const bool sprint)
{
    const plib_aseprite_t *const doc = current_doc(game);

    if (game->view == VIEW_BATTLE)
    {
        static const char *const names[OUTFIT_COUNT] = { "run", "run_crown", "run_nosword" };

        if (sprint)
        {
            return tag_or(doc, "angry_run", names[game->outfit]);
        }

        return tag_or(doc, names[game->outfit], "run");
    }

    if (fabsf(move.y) > fabsf(move.x))
    {
        return plib_aseprite_find_tag(doc, move.y < 0.0f ? "run_up" : "run_down");
    }

    return plib_aseprite_find_tag(doc, "run");
}

/** @brief Plays a tag once, then the state machine returns to idle. */
static void play_once(game_t *const game, const char *const name)
{
    const plib_aseprite_t *const doc = current_doc(game);
    const int tag = plib_aseprite_find_tag(doc, name);

    if (tag == PLIB_ASEPRITE_NO_TAG)
    {
        char text[96];
        snprintf(text, sizeof(text), "No \"%s\" tag in this file", name);
        set_status(game, text);
        return;
    }

    plib_aseprite_anim_play(&game->anim, doc, tag);

    game->anim.repeat = 1; /* the files loop every tag; actions play once */
    game->anim.speed = game->speed;
    game->action = ACTION_ONE_SHOT;
}

static void die(game_t *const game)
{
    play_once(game, "death");

    if (game->action == ACTION_ONE_SHOT)
    {
        game->action = ACTION_DEAD;
    }
}

static void revive(game_t *const game)
{
    game->action = ACTION_NONE;

    plib_aseprite_anim_play(&game->anim, current_doc(game), idle_tag(game));

    game->anim.speed = game->speed;
}

static void preview(game_t *const game, const int direction)
{
    const plib_aseprite_t *const doc = current_doc(game);

    if (doc->tag_count == 0)
    {
        return;
    }

    if (game->action == ACTION_PREVIEW)
    {
        game->preview_tag = (game->preview_tag + direction + doc->tag_count) % doc->tag_count;
    }
    else if (game->anim.tag != PLIB_ASEPRITE_NO_TAG)
    {
        game->preview_tag = game->anim.tag;
    }

    plib_aseprite_anim_play(&game->anim, doc, game->preview_tag);

    game->anim.speed = game->speed;
    game->action = ACTION_PREVIEW;
}

static void switch_view(game_t *const game)
{
    for (int offset = 1; offset <= VIEW_COUNT; ++offset)
    {
        const view_t next = (view_t)((game->view + offset) % VIEW_COUNT);

        if (game->bodies[next].loaded)
        {
            game->view = next;
            break;
        }
    }

    game->preview_tag = 0;

    revive(game);
}

static void update(game_t *const game, const float delta_seconds)
{
    const plib_input_t *const input = &game->input;
    const plib_aseprite_t *const doc = current_doc(game);

    if (plib_input_pressed(input, BUTTON_SWITCH_VIEW))
    {
        switch_view(game);
        return;
    }

    if (plib_input_pressed(input, BUTTON_PAUSE))
    {
        game->paused = !game->paused;
    }

    if (plib_input_pressed(input, BUTTON_SLOWER) || plib_input_pressed(input, BUTTON_FASTER))
    {
        game->speed *= plib_input_pressed(input, BUTTON_FASTER) ? 2.0f : 0.5f;
        game->speed = game->speed < 0.125f ? 0.125f : (game->speed > 4.0f ? 4.0f : game->speed);
        game->anim.speed = game->speed;
    }

    if (plib_input_pressed(input, BUTTON_OUTFIT) && game->view == VIEW_BATTLE)
    {
        game->outfit = (outfit_t)((game->outfit + 1) % OUTFIT_COUNT);
        char text[64];
        snprintf(text, sizeof(text), "Outfit: %s", outfit_names[game->outfit]);
        set_status(game, text);

        if (game->action == ACTION_NONE)
        {
            plib_aseprite_anim_set(&game->anim, doc, idle_tag(game));
        }
    }

    /* Actions.  The dead only revive. */
    if (game->action == ACTION_DEAD)
    {
        if (plib_input_pressed(input, BUTTON_REVIVE) || plib_input_pressed(input, BUTTON_ATTACK))
        {
            revive(game);
        }
    }
    else if (plib_input_pressed(input, BUTTON_DIE))
    {
        die(game);
    }
    else if (plib_input_pressed(input, BUTTON_ATTACK))
    {
        play_once(game, "attack"); /* the map sprite has none: says so */
    }
    else if (plib_input_pressed(input, BUTTON_HIT))
    {
        play_once(game, "hit");
    }
    else if (plib_input_pressed(input, BUTTON_GROOVE))
    {
        if (game->view == VIEW_MAP)
        {
            play_once(game, "groove");
        }
        else
        {
            play_once(game, "emote_dance");

            game->action = ACTION_PREVIEW; /* dance until you move */
            game->anim.repeat = 0;
        }
    }
    else if (plib_input_pressed(input, BUTTON_PREV_TAG))
    {
        preview(game, -1);
    }
    else if (plib_input_pressed(input, BUTTON_NEXT_TAG))
    {
        preview(game, 1);
    }

    /* Movement: free unless an action owns the body; moving ends previews. */
    Vector2 move = input->move;

    if (game->view == VIEW_BATTLE)
    {
        move.y = 0.0f;
    }

    const bool moving = fabsf(move.x) > 0.01f || fabsf(move.y) > 0.01f;

    if (game->action == ACTION_PREVIEW && moving)
    {
        game->action = ACTION_NONE;
    }

    if (game->action == ACTION_NONE)
    {
        const bool sprint = plib_input_held(input, BUTTON_SPRINT);

        if (moving)
        {
            float speed = game->view == VIEW_MAP ? MAP_SPEED : (sprint ? SPRINT_SPEED : RUN_SPEED);
            Vector2 *const position = &game->position[game->view];
            position->x += move.x * speed * delta_seconds;
            position->y += move.y * speed * delta_seconds;

            if (fabsf(move.x) > 0.01f)
            {
                game->facing_left = move.x < 0.0f;
            }

            if (plib_aseprite_anim_set(&game->anim, doc, run_tag(game, move, sprint)))
            {
                game->anim.speed = game->speed;
            }
        }
        else if (plib_aseprite_anim_set(&game->anim, doc, idle_tag(game)))
        {
            game->anim.speed = game->speed;
        }
    }

    /* Keep her on screen. */
    const body_t *const body = current_body(game);
    Vector2 *const position = &game->position[game->view];
    const float half_width = (float)body->sprite.doc.width * body->scale * 0.25f;
    position->x = position->x < half_width ? half_width : position->x;
    position->x = position->x > SCREEN_WIDTH - half_width ? SCREEN_WIDTH - half_width : position->x;

    if (game->view == VIEW_MAP)
    {
        position->y = position->y < 200.0f ? 200.0f : position->y;
        position->y = position->y > SCREEN_HEIGHT - 40.0f ? SCREEN_HEIGHT - 40.0f : position->y;
    }
    else
    {
        position->y = BATTLE_GROUND_Y;
    }

    if (!game->paused)
    {
        plib_aseprite_anim_update(&game->anim, doc, delta_seconds);
    }

    if (game->action == ACTION_ONE_SHOT && game->anim.finished)
    {
        game->action = ACTION_NONE;

        plib_aseprite_anim_play(&game->anim, doc, idle_tag(game));

        game->anim.speed = game->speed;
    }

    if (game->status_time > 0.0f)
    {
        game->status_time -= delta_seconds;
    }
}

/* --- Drawing --------------------------------------------------------------- */

static void draw_background(const game_t *const game)
{
    if (game->view == VIEW_BATTLE)
    {
        DrawRectangleGradientV(0, 0, SCREEN_WIDTH, (int)BATTLE_GROUND_Y, (Color){ 92, 148, 214, 255 }, (Color){ 186, 222, 240, 255 });
        DrawRectangle(0, (int)BATTLE_GROUND_Y - 12, SCREEN_WIDTH, SCREEN_HEIGHT - (int)BATTLE_GROUND_Y + 12, (Color){ 96, 160, 72, 255 });
        DrawRectangle(0, (int)BATTLE_GROUND_Y - 12, SCREEN_WIDTH, 6, (Color){ 128, 192, 92, 255 });
        return;
    }

    /* Map: a checkerboard of grass tiles, Wargroove style. */
    const int tile = 48 * 2;

    for (int y = 0; y < SCREEN_HEIGHT; y += tile)
    {
        for (int x = 0; x < SCREEN_WIDTH; x += tile)
        {
            const bool dark = ((x + y) / tile) % 2 == 0;

            DrawRectangle(x, y, tile, tile, dark ? (Color){ 104, 168, 80, 255 } : (Color){ 116, 180, 88, 255 });
        }
    }
}

static void draw_tag_list(const game_t *const game, const plib_aseprite_t *const doc)
{
    const int x = SCREEN_WIDTH - 230;
    const int line_height = 15;

    DrawRectangle(x - 10, 8, 232, 22 + doc->tag_count * line_height, Fade(BLACK, 0.45f));
    plib_draw_text_shadowed("Tags (Q / E)", x, 14, 10, RAYWHITE, 1, BLACK);

    for (int tag_index = 0; tag_index < doc->tag_count; ++tag_index)
    {
        const plib_aseprite_tag_t *const tag = &doc->tags[tag_index];
        const bool current = tag_index == game->anim.tag;
        const int y = 30 + tag_index * line_height;

        if (current)
        {
            DrawRectangle(x - 6, y - 2, 222, line_height, Fade(GOLD, 0.35f));
        }

        DrawRectangle(x - 4, y + 2, 6, 6, tag->color);
        plib_draw_text_shadowed(TextFormat("%-22s %3d-%3d", tag->name, tag->from, tag->to), x + 8, y, 10, current ? GOLD : RAYWHITE, 1, BLACK);
    }
}

static void draw_hud(const game_t *const game)
{
    const body_t *const body = &game->bodies[game->view];
    const plib_aseprite_t *const doc = &body->sprite.doc;
    const plib_aseprite_anim_t *const anim = &game->anim;
    const char *const tag_name = anim->tag != PLIB_ASEPRITE_NO_TAG ? doc->tags[anim->tag].name : "(all frames)";

    DrawRectangle(8, 8, 470, 132, Fade(BLACK, 0.45f));
    plib_draw_text_shadowed(game->view == VIEW_BATTLE ? "BATTLE  battle_mercia.ase" : "MAP  map_mercia.ase", 18, 16, 20, GOLD, 2, BLACK);
    plib_draw_text_shadowed(TextFormat("tag  %s   frame %d (%d..%d)   %d ms", tag_name, anim->frame, anim->from, anim->to, doc->frames[anim->frame].duration_ms), 18, 44, 10, RAYWHITE, 1, BLACK);
    char repeat[32];
    snprintf(repeat, sizeof(repeat), anim->repeat > 0 ? " of %d" : " (loop)", anim->repeat);
    plib_draw_text_shadowed(TextFormat("pass %d%s   speed x%.3g%s%s%s", anim->pass, repeat,
                                     game->speed, game->paused ? "   PAUSED" : "",
                                     game->view == VIEW_BATTLE ? "   outfit " : "",
                                     game->view == VIEW_BATTLE ? outfit_names[game->outfit] : ""),
                          18, 60, 10, RAYWHITE, 1, BLACK);

    const float progress = plib_aseprite_anim_progress(anim, doc);

    DrawRectangle(18, 78, 450, 8, Fade(RAYWHITE, 0.25f));
    DrawRectangle(18, 78, (int)(450 * progress), 8, GOLD);

    const char *const help =
        game->view == VIEW_BATTLE
            ? "Left/Right run  Shift sprint  X attack  H hit  K die  R revive\n"
              "C outfit  G dance  Q/E preview tags  P pause  [ ] speed  Tab map view"
            : "Arrows/WASD run  H hit  G groove  K die  R revive\n"
              "Q/E preview tags  P pause  [ ] speed  Tab battle view";

    plib_draw_text_shadowed(help, 18, 98, 10, RAYWHITE, 1, BLACK);

    if (game->status_time > 0.0f)
    {
        plib_draw_text_centered(game->status, SCREEN_WIDTH / 2, SCREEN_HEIGHT - 40, 20, RAYWHITE, 2, BLACK);
    }

    draw_tag_list(game, doc);
}

static void draw(const game_t *const game)
{
    BeginDrawing();
    ClearBackground(BLACK);

    const body_t *const body = &game->bodies[game->view];

    if (!body->loaded)
    {
        plib_draw_text_shadowed(body->error, 20, 20, 20, RED, 2, BLACK);
        plib_draw_text_shadowed("Pass the folder with battle_mercia.ase and map_mercia.ase as the first argument.", 20, 50, 20, RAYWHITE, 2, BLACK);
        EndDrawing();
        return;
    }

    draw_background(game);

    const Vector2 position = game->position[game->view];

    if (game->view == VIEW_MAP)
    {
        DrawEllipse((int)position.x, (int)position.y, 26.0f, 9.0f, Fade(BLACK, 0.25f));
    }

    plib_aseprite_sprite_draw(&body->sprite, game->anim.frame, position, body->pivot, body->scale, game->facing_left, WHITE);
    draw_hud(game);
    EndDrawing();
}

/* --- Capture: a scripted session for unattended checks --------------------- */

typedef struct script_step_s
{
    int start;  /**< first step (60 per second) */
    int length; /**< steps the buttons are held */
    int buttons[3];
} script_step_t;

#define HOLD(start, length, ...) { start, length, { __VA_ARGS__ } }

static const script_step_t script[] =
{
    HOLD(30, 50, BUTTON_RIGHT + 1),                    /* run right            */
    HOLD(90, 1, BUTTON_ATTACK + 1),                    /* attack               */
    HOLD(240, 40, BUTTON_LEFT + 1, BUTTON_SPRINT + 1), /* angry run left       */
    HOLD(300, 1, BUTTON_OUTFIT + 1),                   /* crown                */
    HOLD(330, 1, BUTTON_DIE + 1),                      /* death                */
    HOLD(480, 1, BUTTON_REVIVE + 1),
    HOLD(500, 1, BUTTON_GROOVE + 1),                   /* dance                */
    HOLD(560, 1, BUTTON_SWITCH_VIEW + 1),              /* map view             */
    HOLD(580, 30, BUTTON_UP + 1),                      /* run_up               */
    HOLD(615, 4, BUTTON_LEFT + 1),                     /* face left            */
    HOLD(620, 30, BUTTON_DOWN + 1),                    /* run_down             */
    HOLD(660, 1, BUTTON_GROOVE + 1),                   /* groove               */
};

static const struct
{
    int step;
    const char *name;
}
shots[] =
{
    { 70, "01_battle_run" },
    { 125, "02_battle_attack" },
    { 270, "03_battle_angry_run_left" },
    { 315, "04_battle_crown_idle" },
    { 470, "05_battle_dead" },
    { 540, "06_battle_dance" },
    { 600, "07_map_run_up" },
    { 640, "08_map_run_down" },
    { 700, "09_map_groove" },
};

static void scripted_input(game_t *const game, const int step)
{
    plib_input_frame_t frame;
    memset(&frame, 0, sizeof(frame));

    for (size_t index = 0; index < sizeof(script) / sizeof(script[0]); ++index)
    {
        if (step >= script[index].start && step < script[index].start + script[index].length)
        {
            for (int slot = 0; slot < 3; ++slot)
            {
                if (script[index].buttons[slot] > 0)
                {
                    frame.down[script[index].buttons[slot] - 1] = true;
                }
            }
        }
    }

    plib_input_apply(&game->input, &input_config, &frame);
}

/* --- Main ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    char capture_dir[512];
    plib_devtools_args_t args;
    plib_devtools_parse_args(argc, argv, NULL, capture_dir, sizeof(capture_dir), &args);

    const char *folder = PLIB_MERCIA_DIR;

    for (int index = 1; index < argc; ++index)
    {
        if (strcmp(argv[index], "--capture") == 0)
        {
            ++index;
        }
        else if (argv[index][0] != '-')
        {
            folder = argv[index];
        }
    }

    const bool capturing = args.mode == PLIB_DEVTOOLS_MODE_CAPTURE;

    SetConfigFlags(FLAG_VSYNC_HINT);
    InitWindow(SCREEN_WIDTH, SCREEN_HEIGHT, "petelib - Aseprite importer: Mercia");
    SetTargetFPS(60);

    static game_t game;
    memset(&game, 0, sizeof(game));
    load_body(&game.bodies[VIEW_BATTLE], folder, "battle_mercia.ase", BATTLE_SCALE);
    load_body(&game.bodies[VIEW_MAP], folder, "map_mercia.ase", MAP_SCALE);

    game.speed = 1.0f;
    game.position[VIEW_BATTLE] = (Vector2){ SCREEN_WIDTH * 0.4f, BATTLE_GROUND_Y };
    game.position[VIEW_MAP] = (Vector2){ SCREEN_WIDTH * 0.45f, SCREEN_HEIGHT * 0.65f };

    if (!game.bodies[VIEW_BATTLE].loaded && game.bodies[VIEW_MAP].loaded)
    {
        game.view = VIEW_MAP;
    }

    if (game.bodies[game.view].loaded)
    {
        revive(&game);
    }

    int step = 0;
    size_t next_shot = 0;
    const size_t shot_count = sizeof(shots) / sizeof(shots[0]);

    while (!WindowShouldClose())
    {
        float delta_seconds = GetFrameTime();

        if (capturing)
        {
            scripted_input(&game, step);

            delta_seconds = CAPTURE_STEP;
        }
        else
        {
            plib_input_poll(&game.input, &input_config);

            delta_seconds = delta_seconds > 0.1f ? 0.1f : delta_seconds;
        }

        if (game.bodies[game.view].loaded)
        {
            update(&game, delta_seconds);
        }

        plib_input_end_step(&game.input);
        draw(&game);

        if (capturing)
        {
            if (next_shot < shot_count && step == shots[next_shot].step)
            {
                plib_devtools_save_png(LoadImageFromScreen(), capture_dir, shots[next_shot].name, false);

                next_shot += 1;
            }

            if (next_shot >= shot_count || !game.bodies[game.view].loaded)
            {
                break;
            }
        }

        step += 1;
    }

    for (int view_index = 0; view_index < VIEW_COUNT; ++view_index)
    {
        if (game.bodies[view_index].loaded)
        {
            plib_aseprite_sprite_unload(&game.bodies[view_index].sprite);
        }
    }

    CloseWindow();
    return 0;
}
