/**
 * @file petelib_synth_api.c
 * @brief The synthesizer as a plugin (see petelib_synth_api.h).
 */

#include <math.h>

#include "petelib_internal.h"
#include "petelib_synth.h"

static plib_result_t render_voice(float *const samples, const int32_t sample_count, const plib_synth_render_t *const render)
{
    if (samples == NULL || sample_count <= 0 || render == NULL || render->struct_size < sizeof(*render) || render->voice == NULL || render->sample_rate <= 0 || render->noise == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    plib_synth_render_voice_from(samples, sample_count, render->start_sample, render->voice, render->sample_rate, render->is_looping, render->noise);
    return PLIB_OK;
}

static float get_noise(uint32_t *const noise)
{
    return (noise != NULL) ? plib_synth_noise_sample_from(noise) : 0.0f;
}

static plib_result_t convert_to_16_bit(const float *const samples, const int32_t sample_count, int16_t *const out_samples)
{
    if (samples == NULL || out_samples == NULL || sample_count < 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    for (int32_t index = 0; index < sample_count; ++index)
    {
        out_samples[index] = plib_synth_limit_sample(samples[index]);
    }

    return PLIB_OK;
}

static const plib_synth_api_t synth_api = {
    .struct_size = sizeof(plib_synth_api_t),
    .render_voice = render_voice,
    .get_noise = get_noise,
    .convert_to_16_bit = convert_to_16_bit,
};

PLIB_INTERNAL_DEFINE_PLUGIN(synth, SYNTH, synth_api, NULL, 0)
