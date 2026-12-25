/**
 * @file petelib_synth.h
 * @brief Small procedural audio synthesizer shared by the raylib remake projects.
 *
 * Games provide recipes; this module renders voices into mono float mixes and
 * converts those mixes to raylib Waves.
 */

#ifndef PETELIB_SYNTH_H
#define PETELIB_SYNTH_H

#include <stdbool.h>

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_SYNTH_MAX_ARP_STEPS 6

    typedef enum plib_synth_oscillator_e
    {
        PLIB_SYNTH_OSCILLATOR_SINE = 0,
        PLIB_SYNTH_OSCILLATOR_SQUARE,
        PLIB_SYNTH_OSCILLATOR_SAW,
        PLIB_SYNTH_OSCILLATOR_TRIANGLE,
        PLIB_SYNTH_OSCILLATOR_NOISE
    } plib_synth_oscillator_t;

    typedef enum plib_synth_envelope_e
    {
        PLIB_SYNTH_ENVELOPE_DECAY = 0,
        PLIB_SYNTH_ENVELOPE_HOLD
    } plib_synth_envelope_t;

    typedef struct plib_synth_voice_s
    {
        plib_synth_oscillator_t oscillator;
        float frequency_start;
        float frequency_end;
        float duration;
        float attack;
        float volume;
        float lowpass;
        float delay;
        float arp_step_seconds;
        int arp_count;
        float arp_ratios[PLIB_SYNTH_MAX_ARP_STEPS];
        plib_synth_envelope_t envelope;
        float curve;
        float vibrato_rate;
        float vibrato_depth;
    } plib_synth_voice_t;

    /**
     * @brief Seeds the noise generator.
     *
     * Set once before rendering a game's recipes to retain reproducible noise.
     * @param seed The noise seed.
     */
    void plib_synth_set_noise_seed(unsigned int seed);

    /**
     * @brief Next reproducible white-noise sample from the shared synthesizer stream.
     *
     * Useful for real-time audio callbacks alongside rendered synth voices.
     * @return The noise sample.
     */
    float plib_synth_noise_sample(void);

    /**
     * @brief Mixes a voice into a float buffer.
     * @param[in,out] buffer Mono mix to add the voice to.
     * @param sample_count Length of `buffer` in samples.
     * @param start_sample Sample at which the voice starts.
     * @param voice The voice to render.
     * @param sample_rate Samples per second.
     * @param wrap Loops the voice's tail for seamless music.
     */
    void plib_synth_render_voice(float *buffer, int sample_count, int start_sample,
                               const plib_synth_voice_t *voice, int sample_rate, bool wrap);

    /**
     * @brief Converts a float mix to mono, signed 16-bit PCM.
     * @param buffer The mono mix.
     * @param sample_count Length of `buffer` in samples.
     * @param sample_rate Samples per second.
     * @return A Wave that owns the PCM data.
     */
    Wave plib_synth_make_wave(const float *buffer, int sample_count, int sample_rate);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_SYNTH_H */
