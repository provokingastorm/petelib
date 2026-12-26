/**
 * @file petelib_input_api.c
 * @brief The input mapper as a plugin (see petelib_input_api.h).
 */

#include "petelib_input.h"
#include "petelib_internal.h"

struct plib_input_pad_s
{
    const plib_core_api_t *core;
    plib_input_config_t config; /**< its `bindings` point at the copy below */
    plib_input_binding_t bindings[PLIB_INPUT_MAX_BUTTONS];
    plib_input_t input;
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
        plib_input_poll(&pad->input, &pad->config);
    }
}

static plib_result_t pad_apply(plib_input_pad_t *const pad, const plib_input_sample_t *const sample)
{
    plib_input_frame_t frame;

    if (pad == NULL || sample == NULL || sample->struct_size < sizeof(*sample))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    memset(&frame, 0, sizeof(frame));

    for (int button = 0; button < PLIB_INPUT_MAX_BUTTONS; ++button)
    {
        frame.down[button] = ((sample->down >> button) & 1u) != 0;
        frame.from_pad[button] = ((sample->from_pad >> button) & 1u) != 0;
    }

    frame.stick = (Vector2){ sample->stick.x, sample->stick.y };
    plib_input_apply(&pad->input, &pad->config, &frame);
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
};

PLIB_INTERNAL_DEFINE_PLUGIN(input, INPUT, input_api, NULL, 0)
