/*
 * test_input.c - checks for petelib's input mapper.
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_test_input.
 * Exits with 0 when every check passes.
 *
 * Devices are faked: each test builds pl_input_frame_t values and feeds
 * them to pl_input_apply, which is everything pl_input_poll does after
 * sampling raylib.
 */

#include <stdio.h>
#include <string.h>

#include "petelib_input.h"

static int checks_run = 0;
static int checks_failed = 0;

#define CHECK(condition)                                                                           \
    do                                                                                             \
    {                                                                                              \
        checks_run += 1;                                                                           \
        if (!(condition))                                                                          \
        {                                                                                          \
            checks_failed += 1;                                                                    \
            printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);                        \
        }                                                                                          \
    } while (0)

enum
{
    BUTTON_JUMP = 0,
    BUTTON_LEFT,
    BUTTON_RIGHT,
    BUTTON_UP,
    BUTTON_DOWN,
    BUTTON_COUNT
}
;

static const pl_input_binding_t bindings[BUTTON_COUNT] =
{
    [BUTTON_JUMP] =
    {
        .keys =
        {
            KEY_SPACE
        }
    }
    , [BUTTON_LEFT] =
    {
        .keys =
        {
            KEY_A
        }
    }
    ,
    [BUTTON_RIGHT] =
    {
        .keys =
        {
            KEY_D
        }
    }
    ,    [BUTTON_UP] =
    {
        .keys =
        {
            KEY_W
        }
    }
    ,
    [BUTTON_DOWN] =
    {
        .keys =
        {
            KEY_S
        }
    }
    ,
}
;

static const pl_input_config_t config =
{
    .bindings = bindings,
    .button_count = BUTTON_COUNT,
    .left = BUTTON_LEFT,
    .right = BUTTON_RIGHT,
    .up = BUTTON_UP,
    .down = BUTTON_DOWN,
    .stick_deadzone = 0.25f,
    .stick_menu_threshold = 0.6f,
}
;

static pl_input_frame_t keys(const int button)
{
    pl_input_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    if (button >= 0)
    {
        frame.down[button] = true;
    }
    return frame;
}

static pl_input_frame_t pad_button(const int button)
{
    pl_input_frame_t frame = keys(button);
    frame.from_pad[button] = true;
    return frame;
}

static pl_input_frame_t stick(const float x, const float y)
{
    pl_input_frame_t frame = keys(-1);
    frame.stick = (Vector2)
    {
        x, y
    }
    ;
    return frame;
}

/* A press latches until a step sees it, and only the edge counts. */
static void test_presses_latch(void)
{
    pl_input_t input;
    memset(&input, 0, sizeof(input));
    const pl_input_frame_t jump = keys(BUTTON_JUMP);
    const pl_input_frame_t nothing = keys(-1);

    pl_input_apply(&input, &config, &jump);
    CHECK(pl_input_pressed(&input, BUTTON_JUMP) && pl_input_held(&input, BUTTON_JUMP));

    /* A frame with no step in it: still pressed, still held. */
    pl_input_apply(&input, &config, &jump);
    CHECK(pl_input_pressed(&input, BUTTON_JUMP));
    pl_input_end_step(&input);
    CHECK(!pl_input_pressed(&input, BUTTON_JUMP) && pl_input_held(&input, BUTTON_JUMP));

    /* Holding does not press again. */
    pl_input_apply(&input, &config, &jump);
    CHECK(!pl_input_pressed(&input, BUTTON_JUMP));

    /* Tapped and released inside one frame-to-frame gap with no step: the
     * press survives the release. */
    pl_input_apply(&input, &config, &nothing);
    pl_input_apply(&input, &config, &jump);
    pl_input_apply(&input, &config, &nothing);
    CHECK(pl_input_pressed(&input, BUTTON_JUMP) && !pl_input_held(&input, BUTTON_JUMP));

    CHECK(!pl_input_pressed(&input, -1) && !pl_input_held(&input, PL_INPUT_MAX_BUTTONS));
}

/* Directions from buttons; a deflected stick replaces each axis. */
static void test_move(void)
{
    pl_input_t input;
    memset(&input, 0, sizeof(input));
    pl_input_frame_t frame = keys(BUTTON_LEFT);
    frame.down[BUTTON_DOWN] = true;
    pl_input_apply(&input, &config, &frame);
    CHECK(input.move.x == -1.0f && input.move.y == 1.0f);

    frame.down[BUTTON_RIGHT] = true; /* left + right cancel  */
    pl_input_apply(&input, &config, &frame);
    CHECK(input.move.x == 0.0f && input.move.y == 1.0f);

    frame.stick = (Vector2)
    {
        0.4f, 0.0f
    }
    ; /* stick x wins, y kept */
    pl_input_apply(&input, &config, &frame);
    CHECK(input.move.x == 0.4f && input.move.y == 1.0f);
}

/* Menus: a firm flick presses a direction once, not every frame. */
static void test_stick_flicks(void)
{
    pl_input_t input;
    memset(&input, 0, sizeof(input));
    const pl_input_frame_t half = stick(0.5f, 0.0f);
    const pl_input_frame_t full = stick(0.9f, 0.0f);
    const pl_input_frame_t up = stick(0.0f, -0.9f);

    pl_input_apply(&input, &config, &half);
    CHECK(!pl_input_pressed(&input, BUTTON_RIGHT));
    pl_input_apply(&input, &config, &full);
    CHECK(pl_input_pressed(&input, BUTTON_RIGHT));
    CHECK(!pl_input_held(&input, BUTTON_RIGHT)); /* a flick is not a hold */
    pl_input_end_step(&input);
    pl_input_apply(&input, &config, &full);
    CHECK(!pl_input_pressed(&input, BUTTON_RIGHT));
    pl_input_apply(&input, &config, &up);
    CHECK(pl_input_pressed(&input, BUTTON_UP) && !pl_input_pressed(&input, BUTTON_DOWN));
}

/* Prompts follow whichever device was used last. */
static void test_device_tracking(void)
{
    pl_input_t input;
    memset(&input, 0, sizeof(input));
    const pl_input_frame_t pad_jump = pad_button(BUTTON_JUMP);
    const pl_input_frame_t key_jump = keys(BUTTON_JUMP);
    const pl_input_frame_t nothing = keys(-1);
    const pl_input_frame_t tilt = stick(0.0f, 0.5f);

    pl_input_apply(&input, &config, &pad_jump);
    CHECK(input.using_gamepad);
    pl_input_apply(&input, &config, &nothing);
    CHECK(input.using_gamepad); /* idle keeps the last  */
    pl_input_apply(&input, &config, &key_jump);
    CHECK(!input.using_gamepad);
    pl_input_apply(&input, &config, &tilt);
    CHECK(input.using_gamepad);
}

/* A game without direction buttons, and a zero config, are safe. */
static void test_no_directions(void)
{
    const pl_input_config_t bare =
    {
        .bindings = bindings,
        .button_count = 1,
        .left = PL_INPUT_NO_BUTTON,
        .right = PL_INPUT_NO_BUTTON,
        .up = PL_INPUT_NO_BUTTON,
        .down = PL_INPUT_NO_BUTTON,
        .stick_menu_threshold = 0.6f,
    }
    ;
    pl_input_t input;
    memset(&input, 0, sizeof(input));
    pl_input_frame_t frame = stick(-0.9f, 0.0f);
    frame.down[BUTTON_LEFT] = true; /* outside button_count */
    pl_input_apply(&input, &bare, &frame);
    CHECK(input.move.x == -0.9f);
    CHECK(!input.held[BUTTON_LEFT] && !input.pressed[BUTTON_LEFT]);
}

int main(void)
{
    test_presses_latch();
    test_move();
    test_stick_flicks();
    test_device_tracking();
    test_no_directions();

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
