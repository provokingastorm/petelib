/**
 * @file petelib_input.h
 * @brief The input mapper: merges the keyboard and every connected gamepad into
 * one virtual pad, so a game never asks raylib about keys.
 *
 * A game describes its buttons once, as a table indexed by its own button
 * enum, and keeps a plib_input_t (plain data, zero is a fine start):
 *
 * @code{.c}
 * static const plib_input_binding_t bindings[BUTTON_COUNT] = {
 *     [BUTTON_JUMP] = { .keys = { KEY_SPACE, KEY_Z },
 *                       .pad_buttons = { GAMEPAD_BUTTON_RIGHT_FACE_DOWN } },
 *     [BUTTON_FIRE] = { .keys = { KEY_X },
 *                       .pad_axis = GAMEPAD_AXIS_RIGHT_TRIGGER,
 *                       .pad_axis_threshold = 0.5f },
 *     ...
 * };
 * static const plib_input_config_t config = {
 *     .bindings = bindings, .button_count = BUTTON_COUNT,
 *     .left = BUTTON_LEFT, .right = BUTTON_RIGHT,
 *     .up = BUTTON_UP, .down = BUTTON_DOWN,
 *     .stick_deadzone = 0.25f, .stick_menu_threshold = 0.6f,
 * };
 *
 * plib_input_poll(&game->input, &config);       // once per rendered frame
 * plib_input_end_step(&game->input);            // after each fixed step
 * @endcode
 *
 * What a frame produces is described by plib_input_s.
 *
 * Polling is split in two so the logic can be tested without devices:
 * plib_input_read_devices samples raylib into a plib_input_frame_t, and
 * plib_input_apply turns a frame into the virtual pad's state.
 */

#ifndef PETELIB_INPUT_H
#define PETELIB_INPUT_H

#include <stdbool.h>

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_INPUT_MAX_BUTTONS 32
#define PLIB_INPUT_MAX_KEYS 4
#define PLIB_INPUT_MAX_PAD_BUTTONS 2
#define PLIB_INPUT_MAX_GAMEPADS 4
#define PLIB_INPUT_NO_BUTTON (-1) /**< no such button */

    /**
     * @brief One virtual button.
     *
     * Unused key and pad button entries are 0 (KEY_NULL, GAMEPAD_BUTTON_UNKNOWN), so designated
     * initializers can leave them out.
     */
    typedef struct plib_input_binding_s
    {
        int keys[PLIB_INPUT_MAX_KEYS];               /**< KEY_* */
        int pad_buttons[PLIB_INPUT_MAX_PAD_BUTTONS]; /**< GAMEPAD_BUTTON_* */
        int pad_axis;                              /**< GAMEPAD_AXIS_*, e.g. a trigger */
        float pad_axis_threshold;                  /**< > 0: the axis past this is "down" */
    } plib_input_binding_t;

    /** @brief A game's button table and stick settings. */
    typedef struct plib_input_config_s
    {
        const plib_input_binding_t *bindings; /**< button_count entries */
        int button_count;                   /**< <= PLIB_INPUT_MAX_BUTTONS */
        /** @brief Left direction button, or #PLIB_INPUT_NO_BUTTON. */
        int left;
        /** @brief Right direction button, or #PLIB_INPUT_NO_BUTTON. */
        int right;
        /** @brief Up direction button, or #PLIB_INPUT_NO_BUTTON. */
        int up;
        /** @brief Down direction button, or #PLIB_INPUT_NO_BUTTON. */
        int down;
        float stick_deadzone;       /**< smaller deflections are 0 */
        /** @brief A flick past this presses a direction button. */
        float stick_menu_threshold;
    } plib_input_config_t;

    /** @brief What the devices said this frame. */
    typedef struct plib_input_frame_s
    {
        bool down[PLIB_INPUT_MAX_BUTTONS];
        bool from_pad[PLIB_INPUT_MAX_BUTTONS]; /**< held on a gamepad, not keys */
        Vector2 stick;                       /**< 0 inside the deadzone */
    } plib_input_frame_t;

    /**
     * @brief The virtual pad.
     *
     * A firm stick flick past plib_input_config_s::stick_menu_threshold also presses the matching
     * direction button, so menus work from the stick.
     */
    typedef struct plib_input_s
    {
        /**
         * @brief -1 .. 1 on both axes (y down): the four direction buttons, replaced per axis by
         * the strongest left stick deflection past the deadzone.
         */
        Vector2 move;
        /** @brief The button is down on any device. */
        bool held[PLIB_INPUT_MAX_BUTTONS];
        /**
         * @brief The button went down since the last plib_input_end_step.  Presses are latched, so
         * a simulation that steps 0..N times per frame never loses one or counts one twice.
         */
        bool pressed[PLIB_INPUT_MAX_BUTTONS];
        /** @brief Which device was touched last, for button prompts. */
        bool using_gamepad;
    } plib_input_t;

    /**
     * @brief Reads every device and applies it.  Call once per rendered frame.
     * @param input Virtual pad to update.
     * @param config The game's bindings and stick settings.
     */
    void plib_input_poll(plib_input_t *input, const plib_input_config_t *config);

    /**
     * @brief First half of plib_input_poll: samples raylib's devices.
     * @param config The game's bindings and stick settings.
     * @param[out] frame Receives what the devices said.
     */
    void plib_input_read_devices(const plib_input_config_t *config, plib_input_frame_t *frame);

    /**
     * @brief Second half of plib_input_poll: applies a sampled frame.
     * @param input Virtual pad to update.
     * @param config The game's bindings and stick settings.
     * @param frame The sampled frame to apply.
     */
    void plib_input_apply(plib_input_t *input, const plib_input_config_t *config,
                        const plib_input_frame_t *frame);

    /**
     * @brief Clears the latched presses.
     *
     * Call after each simulation step, and when the screen changes so one press does not count on
     * two screens.
     * @param input Virtual pad to clear.
     */
    void plib_input_end_step(plib_input_t *input);

    /**
     * @brief Did the button go down since the last plib_input_end_step?
     * @param input Virtual pad to query.
     * @param button Button index.
     * @return true if pressed; false if not or if the index is out of range.
     */
    bool plib_input_pressed(const plib_input_t *input, int button);

    /**
     * @brief Is the button down on any device?
     * @param input Virtual pad to query.
     * @param button Button index.
     * @return true if held; false if not or if the index is out of range.
     */
    bool plib_input_held(const plib_input_t *input, int button);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_INPUT_H */
