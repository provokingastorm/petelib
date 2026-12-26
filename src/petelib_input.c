/**
 * @file petelib_input.c
 * @brief Keyboard and gamepads into one virtual pad (see petelib_input.h).
 */

#include "petelib_input.h"

#include <math.h>
#include <string.h>

static bool is_button(const plib_input_config_t *const config, const int button)
{
    return button >= 0 && button < config->button_count && button < PLIB_INPUT_MAX_BUTTONS;
}

/** @brief Is the gamepad connected, and one that counts? */
static bool is_gamepad_used(const int gamepad, const unsigned int gamepad_mask)
{
    return (gamepad_mask == 0 || (gamepad_mask & (1u << gamepad)) != 0) && IsGamepadAvailable(gamepad);
}

/**
 * @brief Is the binding down?
 *
 * Keys win, so a key press never counts as the pad.
 */
static bool binding_down(const plib_input_binding_t *const binding, const unsigned int gamepad_mask, bool *const from_pad)
{
    for (int slot = 0; slot < PLIB_INPUT_MAX_KEYS; ++slot)
    {
        if (binding->keys[slot] != KEY_NULL && IsKeyDown(binding->keys[slot]))
        {
            return true;
        }
    }

    for (int gamepad = 0; gamepad < PLIB_INPUT_MAX_GAMEPADS; ++gamepad)
    {
        if (!is_gamepad_used(gamepad, gamepad_mask))
        {
            continue;
        }

        for (int slot = 0; slot < PLIB_INPUT_MAX_PAD_BUTTONS; ++slot)
        {
            const int pad_button = binding->pad_buttons[slot];

            if (pad_button != GAMEPAD_BUTTON_UNKNOWN && IsGamepadButtonDown(gamepad, pad_button))
            {
                *from_pad = true;
                return true;
            }
        }

        if (binding->pad_axis_threshold > 0.0f &&
            GetGamepadAxisMovement(gamepad, binding->pad_axis) > binding->pad_axis_threshold)
        {
            *from_pad = true;
            return true;
        }
    }

    return false;
}

/** @brief Strongest left stick deflection across connected pads, per axis. */
static Vector2 read_stick(const float deadzone, const unsigned int gamepad_mask)
{
    Vector2 best = { 0.0f, 0.0f };

    for (int gamepad = 0; gamepad < PLIB_INPUT_MAX_GAMEPADS; ++gamepad)
    {
        if (!is_gamepad_used(gamepad, gamepad_mask))
        {
            continue;
        }

        const float x = GetGamepadAxisMovement(gamepad, GAMEPAD_AXIS_LEFT_X);
        const float y = GetGamepadAxisMovement(gamepad, GAMEPAD_AXIS_LEFT_Y);

        if (fabsf(x) > deadzone && fabsf(x) > fabsf(best.x))
        {
            best.x = x;
        }

        if (fabsf(y) > deadzone && fabsf(y) > fabsf(best.y))
        {
            best.y = y;
        }
    }

    return best;
}

void plib_input_read_devices(const plib_input_config_t *const config, plib_input_frame_t *const frame)
{
    memset(frame, 0, sizeof(*frame));

    for (int button = 0; button < config->button_count && button < PLIB_INPUT_MAX_BUTTONS; ++button)
    {
        frame->down[button] = binding_down(&config->bindings[button], config->gamepad_mask, &frame->from_pad[button]);
    }

    frame->stick = read_stick(config->stick_deadzone, config->gamepad_mask);
}

static float held_axis(const plib_input_t *const input, const plib_input_config_t *const config,
                       const int negative, const int positive)
{
    const float low = is_button(config, negative) && input->held[negative] ? 1.0f : 0.0f;
    const float high = is_button(config, positive) && input->held[positive] ? 1.0f : 0.0f;
    return high - low;
}

/** @brief A stick flick across the threshold presses a direction button once. */
static void flick(plib_input_t *const input, const plib_input_config_t *const config, const int button,
                  const bool now_past, const bool was_past)
{
    if (is_button(config, button) && now_past && !was_past)
    {
        input->pressed[button] = true;
    }
}

void plib_input_apply(plib_input_t *const input, const plib_input_config_t *const config,
                    const plib_input_frame_t *const frame)
{
    bool from_pad = false;
    bool any_keyboard = false;

    for (int button = 0; button < config->button_count && button < PLIB_INPUT_MAX_BUTTONS; ++button)
    {
        const bool down = frame->down[button];

        if (down && !input->held[button])
        {
            input->pressed[button] = true;
        }

        input->held[button] = down;
        from_pad = from_pad || (down && frame->from_pad[button]);
        any_keyboard = any_keyboard || (down && !frame->from_pad[button]);
    }

    /* The direction buttons, replaced per axis by a deflected stick. */
    Vector2 move = { held_axis(input, config, config->left, config->right), held_axis(input, config, config->up, config->down) };
    const Vector2 stick = frame->stick;

    if (stick.x != 0.0f)
    {
        move.x = stick.x;
        from_pad = true;
    }

    if (stick.y != 0.0f)
    {
        move.y = stick.y;
        from_pad = true;
    }

    const float threshold = config->stick_menu_threshold;

    flick(input, config, config->left, stick.x < -threshold, input->move.x < -threshold);
    flick(input, config, config->right, stick.x > threshold, input->move.x > threshold);
    flick(input, config, config->up, stick.y < -threshold, input->move.y < -threshold);
    flick(input, config, config->down, stick.y > threshold, input->move.y > threshold);

    input->move = move;

    if (from_pad)
    {
        input->using_gamepad = true;
    }
    else if (any_keyboard)
    {
        input->using_gamepad = false;
    }
}

void plib_input_poll(plib_input_t *const input, const plib_input_config_t *const config)
{
    plib_input_frame_t frame;
    plib_input_read_devices(config, &frame);
    plib_input_apply(input, config, &frame);
}

void plib_input_end_step(plib_input_t *const input)
{
    memset(input->pressed, 0, sizeof(input->pressed));
}

bool plib_input_pressed(const plib_input_t *const input, const int button)
{
    return button >= 0 && button < PLIB_INPUT_MAX_BUTTONS && input->pressed[button];
}

bool plib_input_held(const plib_input_t *const input, const int button)
{
    return button >= 0 && button < PLIB_INPUT_MAX_BUTTONS && input->held[button];
}
