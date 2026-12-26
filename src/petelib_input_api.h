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
#define PLIB_INPUT_API_MINOR 0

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
    } plib_input_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_input_api_t *plib_input_get_api(void);

    /** @brief The input mapper as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_input_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_INPUT_API_H */
