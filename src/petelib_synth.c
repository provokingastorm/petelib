/**
 * @file petelib_synth.c
 * @brief Shared procedural audio renderer for petelib.
 */

#include "petelib_synth.h"

#include <math.h>
#include <stddef.h>

#define PLIB_SYNTH_TWO_PI 6.28318530718f

#define PLIB_SYNTH_DEFAULT_NOISE_SEED 0x2545f491u

/* One per copy of petelib, so a plugin library has its own: see the _from functions. */
static unsigned int noise_state = PLIB_SYNTH_DEFAULT_NOISE_SEED;

void plib_synth_set_noise_seed(const unsigned int seed)
{
    noise_state = seed != 0u ? seed : 1u;
}

float plib_synth_noise_sample_from(unsigned int *const noise)
{
    unsigned int state = *noise != 0u ? *noise : PLIB_SYNTH_DEFAULT_NOISE_SEED; /* 0 would stay 0 */

    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    *noise = state;
    return (float)(state & 0xffffu) / 32767.5f - 1.0f;
}

float plib_synth_noise_sample(void)
{
    return plib_synth_noise_sample_from(&noise_state);
}

static float oscillate(const plib_synth_oscillator_t oscillator, const float phase, unsigned int *const noise)
{
    switch (oscillator)
    {
    case PLIB_SYNTH_OSCILLATOR_SQUARE:
        return phase < 0.5f ? 1.0f : -1.0f;
    case PLIB_SYNTH_OSCILLATOR_SAW:
        return 2.0f * phase - 1.0f;
    case PLIB_SYNTH_OSCILLATOR_TRIANGLE:
        return 1.0f - 4.0f * fabsf(phase - 0.5f);
    case PLIB_SYNTH_OSCILLATOR_NOISE:
        return plib_synth_noise_sample_from(noise);
    case PLIB_SYNTH_OSCILLATOR_SINE:
    default:
        return sinf(phase * PLIB_SYNTH_TWO_PI);
    }
}

static float envelope_at(const plib_synth_voice_t *const voice, const float seconds)
{
    if (seconds < voice->attack)
    {
        return seconds / voice->attack;
    }

    if (voice->envelope == PLIB_SYNTH_ENVELOPE_HOLD)
    {
        const float release_start = voice->duration * 0.75f;

        if (seconds < release_start)
        {
            return 1.0f;
        }

        const float release = 1.0f - (seconds - release_start) / (voice->duration - release_start);
        return release > 0.0f ? release : 0.0f;
    }

    const float decay = 1.0f - (seconds - voice->attack) / (voice->duration - voice->attack);

    if (decay <= 0.0f)
    {
        return 0.0f;
    }

    const float curve = voice->curve > 0.0f ? voice->curve : 2.0f;
    return powf(decay, curve);
}

void plib_synth_render_voice(float *const buffer, const int sample_count, const int start_sample,
                           const plib_synth_voice_t *const voice, const int sample_rate,
                           const bool wrap)
{
    plib_synth_render_voice_from(buffer, sample_count, start_sample, voice, sample_rate, wrap, &noise_state);
}

void plib_synth_render_voice_from(float *const buffer, const int sample_count, const int start_sample,
                                const plib_synth_voice_t *const voice, const int sample_rate,
                                const bool wrap, unsigned int *const noise)
{
    if (buffer == NULL || voice == NULL || noise == NULL || sample_count <= 0 || sample_rate <= 0 ||
        voice->duration <= 0.0f)
    {
        return;
    }

    const int first = start_sample + (int)(voice->delay * (float)sample_rate);
    const int length = (int)(voice->duration * (float)sample_rate);
    const bool sweeps = voice->frequency_end > 0.0f && voice->frequency_start > 0.0f;
    const bool filtered = voice->lowpass > 0.0f && voice->lowpass < 1.0f;
    float phase = 0.0f;
    float filtered_value = 0.0f;

    for (int offset = 0; offset < length; ++offset)
    {
        int index = first + offset;

        if (index < 0)
        {
            continue;
        }

        if (index >= sample_count)
        {
            if (!wrap)
            {
                break;
            }

            index %= sample_count;
        }

        const float seconds = (float)offset / (float)sample_rate;
        const float progress = seconds / voice->duration;

        float frequency = voice->frequency_start;

        if (sweeps)
        {
            frequency *= powf(voice->frequency_end / voice->frequency_start, progress);
        }

        if (voice->arp_count > 0 && voice->arp_step_seconds > 0.0f)
        {
            int step = (int)(seconds / voice->arp_step_seconds);
            step = step >= voice->arp_count ? voice->arp_count - 1 : step;
            frequency *= voice->arp_ratios[step];
        }

        if (voice->vibrato_depth > 0.0f)
        {
            frequency *= 1.0f + voice->vibrato_depth * sinf(PLIB_SYNTH_TWO_PI * voice->vibrato_rate * seconds);
        }

        phase += frequency / (float)sample_rate;
        phase -= floorf(phase);
        float sample = frequency > 0.0f || voice->oscillator == PLIB_SYNTH_OSCILLATOR_NOISE ? oscillate(voice->oscillator, phase, noise) : 0.0f;

        if (filtered)
        {
            filtered_value += voice->lowpass * (sample - filtered_value);
            sample = filtered_value;
        }

        buffer[index] += sample * envelope_at(voice, seconds) * voice->volume;
    }
}

short plib_synth_limit_sample(const float sample)
{
    return (short)(tanhf(sample) * 32000.0f);
}

Wave plib_synth_make_wave(const float *const buffer, const int sample_count, const int sample_rate)
{
    Wave wave = { 0 };

    if (buffer == NULL || sample_count <= 0 || sample_rate <= 0)
    {
        return wave;
    }

    wave.frameCount = (unsigned int)sample_count;
    wave.sampleRate = sample_rate;
    wave.sampleSize = 16;
    wave.channels = 1;
    short *const samples = (short *)MemAlloc((unsigned int)sample_count * (unsigned int)sizeof(short));

    if (samples == NULL)
    {
        wave.frameCount = 0;
        return wave;
    }

    for (int index = 0; index < sample_count; ++index)
    {
        samples[index] = plib_synth_limit_sample(buffer[index]);
    }

    wave.data = samples;
    return wave;
}
