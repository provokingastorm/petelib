/**
 * @file petelib_input_api.h
 * @brief The input mapper's function table and types, without raylib.
 *
 * A pad merges the keyboard and gamepads into one virtual pad.  Create one for
 * each player, and choose gamepads with `gamepad_mask`.  Main thread only.
 */

#ifndef PETELIB_INPUT_API_H
#define PETELIB_INPUT_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_INPUT_API_NAME "plib.input"
#define PLIB_INPUT_API_MAJOR 1
#define PLIB_INPUT_API_MINOR 3
#define PLIB_INPUT_MAX_BINDING_TEXT 96 /**< room for any binding as text, with the English names */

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
        /** @brief Which gamepads count: bit 0 is the first one.  0 means all of them. */
        unsigned int gamepad_mask;
    } plib_input_config_t;

    /** @brief A player's virtual pad. */
    typedef struct plib_input_pad_s plib_input_pad_t;

    /** @brief What the devices said, for tests, replays and network players. */
    typedef struct plib_input_sample_s
    {
        uint32_t struct_size; /**< sizeof(plib_input_sample_t) */
        uint32_t down;        /**< one bit per button */
        uint32_t from_pad;    /**< the ones held on a gamepad */
        plib_vec2_t stick;    /**< 0 inside the deadzone */
    } plib_input_sample_t;

    /** @brief The mouse, or the first finger on a touch screen. */
    typedef struct plib_input_pointer_s
    {
        uint32_t struct_size; /**< set it before the call */
        plib_vec2_t position; /**< in window pixels */
        plib_vec2_t movement; /**< since the last frame */
        float wheel;
        bool is_held;
        bool is_pressed;  /**< this frame */
        bool is_released; /**< this frame */
        bool is_second_held; /**< the right button */
        bool is_second_pressed;
        int32_t touch_count; /**< fingers on the screen */
    } plib_input_pointer_t;

    /**
     * @brief The game's own name for a key or gamepad button, for example from petelib_text_api.h.
     *
     * The ids are the English names of `describe_binding` in lower case, with _ for a space:
     * - space, escape, enter, tab, backspace, insert, delete, left, right, up, down, page_up,
     *   page_down, home, end, caps_lock, left_shift, left_ctrl, left_alt, right_shift,
     *   right_ctrl, right_alt, keypad_enter
     * - pad_up, pad_right, pad_down, pad_left, pad_a, pad_b, pad_x, pad_y, pad_lb, pad_lt, pad_rb,
     *   pad_rt, pad_back, pad_guide, pad_start, pad_left_stick, pad_right_stick (both pressed)
     * - pad_stick_right, pad_stick_down, pad_right_stick_right, pad_right_stick_down
     * - keypad and key: a number follows, as in "Keypad 5"
     * - or: the word between two of them
     *
     * Letters, digits, signs and F1 to F12 are not asked for.
     * @return The name, valid until the next call, or NULL for the English one.
     */
    typedef const char *(*plib_input_name_fn)(void *user, const char *id);

    typedef struct plib_input_api_s
    {
        uint32_t struct_size;
        /** @brief Creates a pad.  The bindings are copied. */
        plib_result_t (*pad_create)(const plib_core_api_t *core, const plib_input_config_t *config, plib_input_pad_t **out_pad);
        void (*pad_destroy)(plib_input_pad_t *pad);
        /** @brief Changes one button's keys, for a controls menu. */
        plib_result_t (*pad_set_binding)(plib_input_pad_t *pad, int32_t button, const plib_input_binding_t *binding);
        plib_result_t (*pad_get_binding)(const plib_input_pad_t *pad, int32_t button, plib_input_binding_t *out_binding);
        /** @brief Reads the devices.  Call once per rendered frame. */
        void (*pad_poll)(plib_input_pad_t *pad);
        /** @brief Uses a sample in place of the devices. */
        plib_result_t (*pad_apply)(plib_input_pad_t *pad, const plib_input_sample_t *sample);
        /** @brief Forgets the presses.  Call after each simulation step. */
        void (*pad_end_step)(plib_input_pad_t *pad);
        bool (*is_pressed)(const plib_input_pad_t *pad, int32_t button);
        bool (*is_held)(const plib_input_pad_t *pad, int32_t button);
        bool (*is_using_gamepad)(const plib_input_pad_t *pad); /**< for button prompts */
        plib_vec2_t (*get_move)(const plib_input_pad_t *pad); /**< -1 .. 1, y down */

        /* Since version 1.1. */

        /**
         * @brief What was pressed this frame, for a "press a button" menu.
         *
         * Fills in one key, gamepad button or trigger of `out_binding`.
         * @param gamepad_mask Which gamepads count, as in the config.
         * @return PLIB_ERROR_NOT_FOUND when nothing was pressed: ask again next frame.
         */
        plib_result_t (*detect_binding)(uint32_t gamepad_mask, plib_input_binding_t *out_binding);
        /** @brief A binding as text for a settings file, for example "key:32 pad:7". */
        plib_result_t (*format_binding)(const plib_input_binding_t *binding, char *out_text, size_t capacity);
        /** @brief Reads such a text.  @return PLIB_ERROR_CORRUPT_DATA when it is something else. */
        plib_result_t (*parse_binding)(const char *text, plib_input_binding_t *out_binding);
        /** @brief A binding for players to read, for example "Space or Pad A".  US key names. */
        plib_result_t (*describe_binding)(const plib_input_binding_t *binding, char *out_text, size_t capacity);
        plib_result_t (*get_pointer)(plib_input_pointer_t *out_pointer);

        /* Since version 1.2. */

        /** @brief The sample that `pad_poll` or `pad_apply` used last, to record it. */
        plib_result_t (*pad_get_sample)(const plib_input_pad_t *pad, plib_input_sample_t *out_sample);

        /* Since version 1.3. */

        /**
         * @brief Like `describe_binding`, with your names, for other languages.
         * @param get_name NULL for the English names.
         * @return PLIB_ERROR_CAPACITY when it doesn't fit, which depends on your names.
         */
        plib_result_t (*describe_binding_with)(const plib_input_binding_t *binding, plib_input_name_fn get_name, void *user, char *out_text, size_t capacity);
    } plib_input_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_input_api_t *plib_input_get_api(void);

    /** @brief The input mapper as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_input_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_INPUT_API_H */
