/**
 * @file petelib_input_api.c
 * @brief The input mapper as a plugin (see petelib_input_api.h).
 */

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "petelib_input.h"
#include "petelib_internal.h"

#define MAX_NAME 64 /**< of a key or gamepad button */

struct plib_input_pad_s
{
    const plib_core_api_t *core;
    plib_input_config_t config; /**< its `bindings` point at the copy below */
    plib_input_binding_t bindings[PLIB_INPUT_MAX_BUTTONS];
    plib_input_t input;
    plib_input_frame_t last_frame;
};

static plib_result_t pad_create(const plib_core_api_t *const core, const plib_input_config_t *const config, plib_input_pad_t **const out_pad)
{
    if (out_pad != NULL)
    {
        *out_pad = NULL;
    }

    if (core == NULL || config == NULL || out_pad == NULL || config->bindings == NULL || config->button_count <= 0 || config->button_count > PLIB_INPUT_MAX_BUTTONS)
    {
        return plib_internal_bad_call(core, PLIB_INPUT_API_NAME, "pad_create: a pointer is NULL, or button_count is out of range");
    }

    plib_input_pad_t *const pad = (plib_input_pad_t *)plib_internal_allocate(core, PLIB_INPUT_API_NAME, sizeof(*pad));

    if (pad == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    memcpy(pad->bindings, config->bindings, (size_t)config->button_count * sizeof(pad->bindings[0]));

    pad->core = core;
    pad->config = *config;
    pad->config.bindings = pad->bindings;
    *out_pad = pad;
    return PLIB_OK;
}

static void pad_destroy(plib_input_pad_t *const pad)
{
    if (pad != NULL)
    {
        pad->core->release(pad);
    }
}

static bool is_button_of(const plib_input_pad_t *const pad, const int32_t button)
{
    return pad != NULL && button >= 0 && button < pad->config.button_count;
}

static plib_result_t pad_set_binding(plib_input_pad_t *const pad, const int32_t button, const plib_input_binding_t *const binding)
{
    if (!is_button_of(pad, button) || binding == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    pad->bindings[button] = *binding;
    return PLIB_OK;
}

static plib_result_t pad_get_binding(const plib_input_pad_t *const pad, const int32_t button, plib_input_binding_t *const out_binding)
{
    if (out_binding == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    memset(out_binding, 0, sizeof(*out_binding));

    if (!is_button_of(pad, button))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    *out_binding = pad->bindings[button];
    return PLIB_OK;
}

static void pad_poll(plib_input_pad_t *const pad)
{
    if (pad != NULL)
    {
        plib_input_read_devices(&pad->config, &pad->last_frame);
        plib_input_apply(&pad->input, &pad->config, &pad->last_frame);
    }
}

static plib_result_t pad_apply(plib_input_pad_t *const pad, const plib_input_sample_t *const sample)
{
    if (pad == NULL || sample == NULL || sample->struct_size < sizeof(*sample))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    plib_input_frame_t *const frame = &pad->last_frame;


    for (int button = 0; button < PLIB_INPUT_MAX_BUTTONS; ++button)
    {
        frame->down[button] = ((sample->down >> button) & 1u) != 0;
        frame->from_pad[button] = ((sample->from_pad >> button) & 1u) != 0;
    }

    frame->stick = (Vector2){ sample->stick.x, sample->stick.y };
    plib_input_apply(&pad->input, &pad->config, frame);
    return PLIB_OK;
}

static plib_result_t pad_get_sample(const plib_input_pad_t *const pad, plib_input_sample_t *const out_sample)
{
    if (pad == NULL || out_sample == NULL || out_sample->struct_size < sizeof(*out_sample))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    out_sample->down = 0;
    out_sample->from_pad = 0;
    out_sample->stick = (plib_vec2_t){ pad->last_frame.stick.x, pad->last_frame.stick.y };

    for (int button = 0; button < PLIB_INPUT_MAX_BUTTONS; ++button)
    {
        out_sample->down |= (uint32_t)pad->last_frame.down[button] << button;
        out_sample->from_pad |= (uint32_t)pad->last_frame.from_pad[button] << button;
    }

    return PLIB_OK;
}

static void pad_end_step(plib_input_pad_t *const pad)
{
    if (pad != NULL)
    {
        plib_input_end_step(&pad->input);
    }
}

static bool is_pressed(const plib_input_pad_t *const pad, const int32_t button)
{
    return pad != NULL && plib_input_pressed(&pad->input, button);
}

static bool is_held(const plib_input_pad_t *const pad, const int32_t button)
{
    return pad != NULL && plib_input_held(&pad->input, button);
}

static bool is_using_gamepad(const plib_input_pad_t *const pad)
{
    return pad != NULL && pad->input.using_gamepad;
}

static plib_vec2_t get_move(const plib_input_pad_t *const pad)
{
    plib_vec2_t move = { 0.0f, 0.0f };

    if (pad != NULL)
    {
        move.x = pad->input.move.x;
        move.y = pad->input.move.y;
    }

    return move;
}

/* ========================================================================== */
/* Rebinding                                                                  */
/* ========================================================================== */

#define FIRST_KEY 32
#define LAST_KEY 348 /**< raylib's highest KEY_* */
#define LAST_PAD_BUTTON GAMEPAD_BUTTON_RIGHT_THUMB
#define LAST_AXIS GAMEPAD_AXIS_RIGHT_TRIGGER
#define TRIGGER_THRESHOLD 0.5f

static plib_result_t detect_binding(const uint32_t gamepad_mask, plib_input_binding_t *const out_binding)
{
    if (out_binding == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    memset(out_binding, 0, sizeof(*out_binding));

    for (int key = FIRST_KEY; key <= LAST_KEY; ++key)
    {
        if (IsKeyPressed(key))
        {
            out_binding->keys[0] = key;
            return PLIB_OK;
        }
    }

    for (int gamepad = 0; gamepad < PLIB_INPUT_MAX_GAMEPADS; ++gamepad)
    {
        if ((gamepad_mask != 0 && (gamepad_mask & (1u << gamepad)) == 0) || !IsGamepadAvailable(gamepad))
        {
            continue;
        }

        for (int button = GAMEPAD_BUTTON_LEFT_FACE_UP; button <= LAST_PAD_BUTTON; ++button)
        {
            const bool is_trigger = button == GAMEPAD_BUTTON_LEFT_TRIGGER_2 || button == GAMEPAD_BUTTON_RIGHT_TRIGGER_2;

            if (IsGamepadButtonPressed(gamepad, button) && !is_trigger)
            {
                out_binding->pad_buttons[0] = button;
                return PLIB_OK;
            }

            /* Triggers are kept as an axis, which works with every gamepad. */
            if (IsGamepadButtonPressed(gamepad, button))
            {
                out_binding->pad_axis = (button == GAMEPAD_BUTTON_LEFT_TRIGGER_2) ? GAMEPAD_AXIS_LEFT_TRIGGER : GAMEPAD_AXIS_RIGHT_TRIGGER;
                out_binding->pad_axis_threshold = TRIGGER_THRESHOLD;
                return PLIB_OK;
            }
        }
    }

    return PLIB_ERROR_NOT_FOUND;
}

/** @brief Adds a word, with `separator` in front if it isn't the first.  @return false when full. */
static bool add_word(char *const text, const size_t capacity, const char *const separator, const char *const word)
{
    const size_t length = strlen(text);
    const int added = snprintf(text + length, capacity - length, "%s%s", (length > 0) ? separator : "", word);

    return added >= 0 && (size_t)added < capacity - length;
}

static plib_result_t format_binding(const plib_input_binding_t *const binding, char *const out_text, const size_t capacity)
{
    char word[48];
    bool is_complete = true;

    if (out_text == NULL || capacity == 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    out_text[0] = '\0';

    if (binding == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    for (int slot = 0; slot < PLIB_INPUT_MAX_KEYS; ++slot)
    {
        if (binding->keys[slot] != KEY_NULL)
        {
            snprintf(word, sizeof(word), "key:%d", binding->keys[slot]);

            is_complete = add_word(out_text, capacity, " ", word) && is_complete;
        }
    }

    for (int slot = 0; slot < PLIB_INPUT_MAX_PAD_BUTTONS; ++slot)
    {
        if (binding->pad_buttons[slot] != GAMEPAD_BUTTON_UNKNOWN)
        {
            snprintf(word, sizeof(word), "pad:%d", binding->pad_buttons[slot]);

            is_complete = add_word(out_text, capacity, " ", word) && is_complete;
        }
    }

    if (binding->pad_axis_threshold > 0.0f)
    {
        snprintf(word, sizeof(word), "axis:%d:%.3g", binding->pad_axis, (double)binding->pad_axis_threshold);

        is_complete = add_word(out_text, capacity, " ", word) && is_complete;
    }

    if (!is_complete)
    {
        out_text[0] = '\0';
        return PLIB_ERROR_CAPACITY;
    }

    return PLIB_OK;
}

/** @brief Reads "name:number" at `*text` and moves past it. */
static bool take_number(const char **const text, const char *const name, const long low, const long high, int *const out_value)
{
    const size_t length = strlen(name);
    char *end = NULL;

    if (strncmp(*text, name, length) != 0)
    {
        return false;
    }

    const long value = strtol(*text + length, &end, 10);

    if (end == *text + length || value < low || value > high)
    {
        return false;
    }

    *out_value = (int)value;
    *text = end;
    return true;
}

static bool take_axis(const char **const text, plib_input_binding_t *const binding)
{
    char *end = NULL;

    if (!take_number(text, "axis:", 0, LAST_AXIS, &binding->pad_axis) || **text != ':')
    {
        return false;
    }

    const double threshold = strtod(*text + 1, &end);

    if (end == *text + 1 || !isfinite(threshold) || threshold <= 0.0 || threshold > 1.0)
    {
        return false;
    }

    binding->pad_axis_threshold = (float)threshold;
    *text = end;
    return true;
}

static plib_result_t parse_binding(const char *text, plib_input_binding_t *const out_binding)
{
    int key_count = 0;
    int button_count = 0;

    if (out_binding == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    memset(out_binding, 0, sizeof(*out_binding));

    if (text == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    while (*text != '\0')
    {
        const bool is_key = key_count < PLIB_INPUT_MAX_KEYS && take_number(&text, "key:", 1, LAST_KEY, &out_binding->keys[key_count]);
        const bool is_button = !is_key && button_count < PLIB_INPUT_MAX_PAD_BUTTONS && take_number(&text, "pad:", 1, LAST_PAD_BUTTON, &out_binding->pad_buttons[button_count]);

        if ((!is_key && !is_button && !take_axis(&text, out_binding)) || (*text != ' ' && *text != '\0'))
        {
            memset(out_binding, 0, sizeof(*out_binding));
            return PLIB_ERROR_CORRUPT_DATA;
        }

        key_count += is_key;
        button_count += is_button;

        while (*text == ' ')
        {
            text += 1;
        }
    }

    return PLIB_OK;
}

typedef struct namer_s
{
    plib_input_name_fn get_name; /**< NULL for the English names */
    void *user;
} namer_t;

/** @brief The game's name for something, or the English one. */
static const char *get_name(const namer_t *const namer, const char *const english)
{
    char id[MAX_NAME];
    size_t length = 0;

    if (namer->get_name == NULL)
    {
        return english;
    }

    for (; english[length] != '\0' && length + 1 < sizeof(id); ++length)
    {
        const char character = english[length];

        id[length] = (character == ' ') ? '_' : (char)tolower((unsigned char)character);
    }

    id[length] = '\0';

    const char *const name = namer->get_name(namer->user, id);

    return (name != NULL) ? name : english;
}

/** @brief The name of a key.  `number` has room for one that is made here. */
static const char *get_key_name(const namer_t *const namer, const int key, char *const number, const size_t capacity)
{
    static const struct
    {
        int key;
        const char *name;
    } names[] = {
        { KEY_SPACE, "Space" }, { KEY_ESCAPE, "Escape" }, { KEY_ENTER, "Enter" }, { KEY_TAB, "Tab" }, { KEY_BACKSPACE, "Backspace" },
        { KEY_INSERT, "Insert" }, { KEY_DELETE, "Delete" }, { KEY_RIGHT, "Right" }, { KEY_LEFT, "Left" }, { KEY_DOWN, "Down" }, { KEY_UP, "Up" },
        { KEY_PAGE_UP, "Page Up" }, { KEY_PAGE_DOWN, "Page Down" }, { KEY_HOME, "Home" }, { KEY_END, "End" }, { KEY_CAPS_LOCK, "Caps Lock" },
        { KEY_LEFT_SHIFT, "Left Shift" }, { KEY_LEFT_CONTROL, "Left Ctrl" }, { KEY_LEFT_ALT, "Left Alt" },
        { KEY_RIGHT_SHIFT, "Right Shift" }, { KEY_RIGHT_CONTROL, "Right Ctrl" }, { KEY_RIGHT_ALT, "Right Alt" }, { KEY_KP_ENTER, "Keypad Enter" },
    };

    for (size_t index = 0; index < sizeof(names) / sizeof(names[0]); ++index)
    {
        if (names[index].key == key)
        {
            return get_name(namer, names[index].name);
        }
    }

    if (key >= KEY_F1 && key <= KEY_F12)
    {
        snprintf(number, capacity, "F%d", key - KEY_F1 + 1);
    }
    else if (key >= KEY_KP_0 && key <= KEY_KP_9)
    {
        snprintf(number, capacity, "%s %d", get_name(namer, "Keypad"), key - KEY_KP_0);
    }
    else if (key > ' ' && key < 127)
    {
        snprintf(number, capacity, "%c", key);
    }
    else
    {
        snprintf(number, capacity, "%s %d", get_name(namer, "Key"), key);
    }

    return number;
}

static const char *get_pad_name(const int button)
{
    static const char *const names[LAST_PAD_BUTTON + 1] = { "?", "Pad Up", "Pad Right", "Pad Down", "Pad Left", "Pad Y", "Pad B", "Pad A", "Pad X", "Pad LB", "Pad LT", "Pad RB", "Pad RT", "Pad Back", "Pad Guide", "Pad Start", "Pad Left Stick", "Pad Right Stick" };

    return (button > 0 && button <= LAST_PAD_BUTTON) ? names[button] : names[0];
}

static plib_result_t describe_binding_with(const plib_input_binding_t *const binding, const plib_input_name_fn get_own_name, void *const user, char *const out_text, const size_t capacity)
{
    static const char *const axis_names[LAST_AXIS + 1] = { "Pad Stick Right", "Pad Stick Down", "Pad Right Stick Right", "Pad Right Stick Down", "Pad LT", "Pad RT" };
    const namer_t namer = { get_own_name, user };
    char number[MAX_NAME];
    char separator[MAX_NAME];
    bool is_complete = true;

    if (out_text == NULL || capacity == 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    out_text[0] = '\0';

    if (binding == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    snprintf(separator, sizeof(separator), " %s ", get_name(&namer, "or"));

    for (int slot = 0; slot < PLIB_INPUT_MAX_KEYS; ++slot)
    {
        if (binding->keys[slot] != KEY_NULL)
        {
            const char *const name = get_key_name(&namer, binding->keys[slot], number, sizeof(number));

            is_complete = add_word(out_text, capacity, separator, name) && is_complete;
        }
    }

    for (int slot = 0; slot < PLIB_INPUT_MAX_PAD_BUTTONS; ++slot)
    {
        if (binding->pad_buttons[slot] != GAMEPAD_BUTTON_UNKNOWN)
        {
            is_complete = add_word(out_text, capacity, separator, get_name(&namer, get_pad_name(binding->pad_buttons[slot]))) && is_complete;
        }
    }

    if (binding->pad_axis_threshold > 0.0f && binding->pad_axis >= 0 && binding->pad_axis <= LAST_AXIS)
    {
        is_complete = add_word(out_text, capacity, separator, get_name(&namer, axis_names[binding->pad_axis])) && is_complete;
    }

    if (!is_complete)
    {
        out_text[0] = '\0';
        return PLIB_ERROR_CAPACITY;
    }

    return PLIB_OK;
}

static plib_result_t describe_binding(const plib_input_binding_t *const binding, char *const out_text, const size_t capacity)
{
    return describe_binding_with(binding, NULL, NULL, out_text, capacity);
}

static plib_result_t get_pointer(plib_input_pointer_t *const out_pointer)
{
    if (out_pointer == NULL || out_pointer->struct_size < sizeof(*out_pointer))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    /* raylib reports the first finger as the mouse too. */
    const Vector2 position = GetMousePosition();
    const Vector2 movement = GetMouseDelta();

    out_pointer->position = (plib_vec2_t){ position.x, position.y };
    out_pointer->movement = (plib_vec2_t){ movement.x, movement.y };
    out_pointer->wheel = GetMouseWheelMove();
    out_pointer->is_held = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    out_pointer->is_pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    out_pointer->is_released = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    out_pointer->is_second_held = IsMouseButtonDown(MOUSE_BUTTON_RIGHT);
    out_pointer->is_second_pressed = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
    out_pointer->touch_count = GetTouchPointCount();
    return PLIB_OK;
}

static const plib_input_api_t input_api = {
    .struct_size = sizeof(plib_input_api_t),
    .pad_create = pad_create,
    .pad_destroy = pad_destroy,
    .pad_set_binding = pad_set_binding,
    .pad_get_binding = pad_get_binding,
    .pad_poll = pad_poll,
    .pad_apply = pad_apply,
    .pad_end_step = pad_end_step,
    .is_pressed = is_pressed,
    .is_held = is_held,
    .is_using_gamepad = is_using_gamepad,
    .get_move = get_move,
    .detect_binding = detect_binding,
    .format_binding = format_binding,
    .parse_binding = parse_binding,
    .describe_binding = describe_binding,
    .get_pointer = get_pointer,
    .pad_get_sample = pad_get_sample,
    .describe_binding_with = describe_binding_with,
};

PLIB_INTERNAL_DEFINE_PLUGIN(input, INPUT, input_api, NULL, 0)
