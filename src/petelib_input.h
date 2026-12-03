/*
 * petelib_input.h
 * ----------------------------------------------------------------------------
 * The input mapper: merges the keyboard and every connected gamepad into one
 * virtual pad, so a game never asks raylib about keys.
 *
 * A game describes its buttons once, as a table indexed by its own button
 * enum, and keeps a pl_input_t (plain data, zero is a fine start):
 *
 *     static const pl_input_binding_t bindings[BUTTON_COUNT] = {
 *         [BUTTON_JUMP] = { .keys = { KEY_SPACE, KEY_Z },
 *                           .pad_buttons = { GAMEPAD_BUTTON_RIGHT_FACE_DOWN } },
 *         [BUTTON_FIRE] = { .keys = { KEY_X },
 *                           .pad_axis = GAMEPAD_AXIS_RIGHT_TRIGGER,
 *                           .pad_axis_threshold = 0.5f },
 *         ...
 *     };
 *     static const pl_input_config_t config = {
 *         .bindings = bindings, .button_count = BUTTON_COUNT,
 *         .left = BUTTON_LEFT, .right = BUTTON_RIGHT,
 *         .up = BUTTON_UP, .down = BUTTON_DOWN,
 *         .stick_deadzone = 0.25f, .stick_menu_threshold = 0.6f,
 *     };
 *
 *     pl_input_poll(&game->input, &config);       once per rendered frame
 *     pl_input_end_step(&game->input);             after each fixed step
 *
 * What a frame produces
 *   held[b]       the button is down on any device
 *   pressed[b]    it went down since the last pl_input_end_step.  Presses
 *                 are latched, so a simulation that steps 0..N times per
 *                 frame never loses one or counts one twice
 *   move          -1 .. 1 on both axes (y down): the four direction
 *                 buttons, replaced per axis by the strongest left stick
 *                 deflection past the deadzone
 *   using_gamepad which device was touched last, for button prompts
 *   A firm stick flick past stick_menu_threshold also presses the matching
 *   direction button, so menus work from the stick.
 *
 * Polling is split in two so the logic can be tested without devices:
 * pl_input_read_devices samples raylib into a pl_input_frame_t, and
 * pl_input_apply turns a frame into the state above.
 * ----------------------------------------------------------------------------
 */

#ifndef PETELIB_INPUT_H
#define PETELIB_INPUT_H

#include <stdbool.h>

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PL_INPUT_MAX_BUTTONS 32
#define PL_INPUT_MAX_KEYS 4
#define PL_INPUT_MAX_PAD_BUTTONS 2
#define PL_INPUT_MAX_GAMEPADS 4
#define PL_INPUT_NO_BUTTON (-1)

    /* One virtual button.  Unused key and pad button entries are 0 (KEY_NULL,
     * GAMEPAD_BUTTON_UNKNOWN), so designated initializers can leave them out. */
    typedef struct pl_input_binding_s
    {
        int keys[PL_INPUT_MAX_KEYS];               /* KEY_*                   */
        int pad_buttons[PL_INPUT_MAX_PAD_BUTTONS]; /* GAMEPAD_BUTTON_*        */
        int pad_axis;                              /* GAMEPAD_AXIS_*, e.g. a trigger        */
        float pad_axis_threshold;                  /* > 0: the axis past this is "down"     */
    }
    pl_input_binding_t;

    typedef struct pl_input_config_s
    {
        const pl_input_binding_t *bindings; /* button_count entries            */
        int button_count;                   /* <= PL_INPUT_MAX_BUTTONS         */
        int left;                           /* direction buttons, or           */
        int right;                          /*   PL_INPUT_NO_BUTTON            */
        int up;
        int down;
        float stick_deadzone;       /* smaller deflections are 0       */
        float stick_menu_threshold; /* a flick past this presses a     */
                                    /*   direction button              */
    }
    pl_input_config_t;

    /* What the devices said this frame. */
    typedef struct pl_input_frame_s
    {
        bool down[PL_INPUT_MAX_BUTTONS];
        bool from_pad[PL_INPUT_MAX_BUTTONS]; /* held on a gamepad, not keys  */
        Vector2 stick;                       /* 0 inside the deadzone        */
    }
    pl_input_frame_t;

    /* The virtual pad. */
    typedef struct pl_input_s
    {
        Vector2 move;
        bool held[PL_INPUT_MAX_BUTTONS];
        bool pressed[PL_INPUT_MAX_BUTTONS];
        bool using_gamepad;
    }
    pl_input_t;

    /* Reads every device and applies it.  Once per rendered frame. */
    void pl_input_poll(pl_input_t *input, const pl_input_config_t *config);

    /* The two halves of pl_input_poll. */
    void pl_input_read_devices(const pl_input_config_t *config, pl_input_frame_t *frame);
    void pl_input_apply(pl_input_t *input, const pl_input_config_t *config,
                        const pl_input_frame_t *frame);

    /* Clears the latched presses.  After each simulation step, and when the
     * screen changes so one press does not count on two screens. */
    void pl_input_end_step(pl_input_t *input);

    bool pl_input_pressed(const pl_input_t *input, int button);
    bool pl_input_held(const pl_input_t *input, int button);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_INPUT_H */
