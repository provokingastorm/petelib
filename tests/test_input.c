/**
 * @file test_input.c
 * @brief Checks for petelib's input mapper.
 *
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_test_input. Exits with
 * 0 when every check passes.
 *
 * Devices are faked: each test builds plib_input_frame_t values and feeds
 * them to plib_input_apply, which is everything plib_input_poll does after
 * sampling raylib.
 */

#include <stdio.h>
#include <string.h>

#include "petelib.h"

static int checks_run = 0;
static int checks_failed = 0;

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

static const plib_input_binding_t bindings[BUTTON_COUNT] =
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

static const plib_input_config_t config =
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

static plib_input_frame_t keys(const int button)
{
    plib_input_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    if (button >= 0)
    {
        frame.down[button] = true;
    }
    return frame;
}

static plib_input_frame_t pad_button(const int button)
{
    plib_input_frame_t frame = keys(button);
    frame.from_pad[button] = true;
    return frame;
}

static plib_input_frame_t stick(const float x, const float y)
{
    plib_input_frame_t frame = keys(-1);
    frame.stick = (Vector2)
    {
        x, y
    }
    ;
    return frame;
}

/** @brief A press latches until a step sees it, and only the edge counts. */
static void test_presses_latch(void)
{
    plib_input_t input;
    memset(&input, 0, sizeof(input));
    const plib_input_frame_t jump = keys(BUTTON_JUMP);
    const plib_input_frame_t nothing = keys(-1);

    plib_input_apply(&input, &config, &jump);
    CHECK(plib_input_pressed(&input, BUTTON_JUMP) && plib_input_held(&input, BUTTON_JUMP));

    /* A frame with no step in it: still pressed, still held. */
    plib_input_apply(&input, &config, &jump);
    CHECK(plib_input_pressed(&input, BUTTON_JUMP));
    plib_input_end_step(&input);
    CHECK(!plib_input_pressed(&input, BUTTON_JUMP) && plib_input_held(&input, BUTTON_JUMP));

    /* Holding does not press again. */
    plib_input_apply(&input, &config, &jump);
    CHECK(!plib_input_pressed(&input, BUTTON_JUMP));

    /* Tapped and released inside one frame-to-frame gap with no step: the
     * press survives the release. */
    plib_input_apply(&input, &config, &nothing);
    plib_input_apply(&input, &config, &jump);
    plib_input_apply(&input, &config, &nothing);
    CHECK(plib_input_pressed(&input, BUTTON_JUMP) && !plib_input_held(&input, BUTTON_JUMP));

    CHECK(!plib_input_pressed(&input, -1) && !plib_input_held(&input, PLIB_INPUT_MAX_BUTTONS));
}

/** @brief Directions from buttons; a deflected stick replaces each axis. */
static void test_move(void)
{
    plib_input_t input;
    memset(&input, 0, sizeof(input));
    plib_input_frame_t frame = keys(BUTTON_LEFT);
    frame.down[BUTTON_DOWN] = true;
    plib_input_apply(&input, &config, &frame);
    CHECK(input.move.x == -1.0f && input.move.y == 1.0f);

    frame.down[BUTTON_RIGHT] = true; /* left + right cancel  */
    plib_input_apply(&input, &config, &frame);
    CHECK(input.move.x == 0.0f && input.move.y == 1.0f);

    frame.stick = (Vector2)
    {
        0.4f, 0.0f
    }
    ; /* stick x wins, y kept */
    plib_input_apply(&input, &config, &frame);
    CHECK(input.move.x == 0.4f && input.move.y == 1.0f);
}

/** @brief Menus: a firm flick presses a direction once, not every frame. */
static void test_stick_flicks(void)
{
    plib_input_t input;
    memset(&input, 0, sizeof(input));
    const plib_input_frame_t half = stick(0.5f, 0.0f);
    const plib_input_frame_t full = stick(0.9f, 0.0f);
    const plib_input_frame_t up = stick(0.0f, -0.9f);

    plib_input_apply(&input, &config, &half);
    CHECK(!plib_input_pressed(&input, BUTTON_RIGHT));
    plib_input_apply(&input, &config, &full);
    CHECK(plib_input_pressed(&input, BUTTON_RIGHT));
    CHECK(!plib_input_held(&input, BUTTON_RIGHT)); /* a flick is not a hold */
    plib_input_end_step(&input);
    plib_input_apply(&input, &config, &full);
    CHECK(!plib_input_pressed(&input, BUTTON_RIGHT));
    plib_input_apply(&input, &config, &up);
    CHECK(plib_input_pressed(&input, BUTTON_UP) && !plib_input_pressed(&input, BUTTON_DOWN));
}

/** @brief Prompts follow whichever device was used last. */
static void test_device_tracking(void)
{
    plib_input_t input;
    memset(&input, 0, sizeof(input));
    const plib_input_frame_t pad_jump = pad_button(BUTTON_JUMP);
    const plib_input_frame_t key_jump = keys(BUTTON_JUMP);
    const plib_input_frame_t nothing = keys(-1);
    const plib_input_frame_t tilt = stick(0.0f, 0.5f);

    plib_input_apply(&input, &config, &pad_jump);
    CHECK(input.using_gamepad);
    plib_input_apply(&input, &config, &nothing);
    CHECK(input.using_gamepad); /* idle keeps the last  */
    plib_input_apply(&input, &config, &key_jump);
    CHECK(!input.using_gamepad);
    plib_input_apply(&input, &config, &tilt);
    CHECK(input.using_gamepad);
}

/** @brief A game without direction buttons, and a zero config, are safe. */
static void test_no_directions(void)
{
    const plib_input_config_t bare =
    {
        .bindings = bindings,
        .button_count = 1,
        .left = PLIB_INPUT_NO_BUTTON,
        .right = PLIB_INPUT_NO_BUTTON,
        .up = PLIB_INPUT_NO_BUTTON,
        .down = PLIB_INPUT_NO_BUTTON,
        .stick_menu_threshold = 0.6f,
    }
    ;
    plib_input_t input;
    memset(&input, 0, sizeof(input));
    plib_input_frame_t frame = stick(-0.9f, 0.0f);
    frame.down[BUTTON_LEFT] = true; /* outside button_count */
    plib_input_apply(&input, &bare, &frame);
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
