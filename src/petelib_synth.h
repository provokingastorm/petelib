/*
 * petelib_synth.h
 * ----------------------------------------------------------------------------
 * Small procedural audio synthesizer shared by the raylib remake projects.
 * Games provide recipes; this module renders voices into mono float mixes and
 * converts those mixes to raylib Waves.
 * ----------------------------------------------------------------------------
 */

#ifndef PETELIB_SYNTH_H
#define PETELIB_SYNTH_H

#include <stdbool.h>

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PL_SYNTH_MAX_ARP_STEPS 6

    typedef enum pl_synth_oscillator_e
    {
        PL_SYNTH_OSCILLATOR_SINE = 0,
        PL_SYNTH_OSCILLATOR_SQUARE,
        PL_SYNTH_OSCILLATOR_SAW,
        PL_SYNTH_OSCILLATOR_TRIANGLE,
        PL_SYNTH_OSCILLATOR_NOISE
    }
    pl_synth_oscillator_t;

    typedef enum pl_synth_envelope_e
    {
        PL_SYNTH_ENVELOPE_DECAY = 0,
        PL_SYNTH_ENVELOPE_HOLD
    }
    pl_synth_envelope_t;

    typedef struct pl_synth_voice_s
    {
        pl_synth_oscillator_t oscillator;
        float frequency_start;
        float frequency_end;
        float duration;
        float attack;
        float volume;
        float lowpass;
        float delay;
        float arp_step_seconds;
        int arp_count;
        float arp_ratios[PL_SYNTH_MAX_ARP_STEPS];
        pl_synth_envelope_t envelope;
        float curve;
        float vibrato_rate;
        float vibrato_depth;
    }
    pl_synth_voice_t;

    /* Set once before rendering a game's recipes to retain reproducible noise. */
    void pl_synth_set_noise_seed(unsigned int seed);

    /* Next reproducible white-noise sample from the shared synthesizer stream.
     * Useful for real-time audio callbacks alongside rendered synth voices. */
    float pl_synth_noise_sample(void);

    /* Mix a voice into a float buffer. `wrap` loops its tail for seamless music. */
    void pl_synth_render_voice(float *buffer, int sample_count, int start_sample,
                               const pl_synth_voice_t *voice, int sample_rate, bool wrap);

    /* Convert a float mix to mono, signed 16-bit PCM owned by the returned Wave. */
    Wave pl_synth_make_wave(const float *buffer, int sample_count, int sample_rate);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_SYNTH_H */
