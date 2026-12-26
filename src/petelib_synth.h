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

#include "petelib_synth_api.h"
#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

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
     * @brief Next noise sample from a stream of the caller's own.
     *
     * The functions without `_from` share one hidden stream, and every plugin library has a
     * hidden stream of its own.  With this one the caller decides who shares what, and can keep
     * the stream in a plugin's state block.
     * @param[in,out] noise State of the stream.  Start it with any seed.
     * @return The noise sample.
     */
    float plib_synth_noise_sample_from(unsigned int *noise);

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
     * @brief plib_synth_render_voice with a noise stream of the caller's own.
     * @param[in,out] buffer Mono mix to add the voice to.
     * @param sample_count Length of `buffer` in samples.
     * @param start_sample Sample at which the voice starts.
     * @param voice The voice to render.
     * @param sample_rate Samples per second.
     * @param wrap Loops the voice's tail for seamless music.
     * @param[in,out] noise State of the stream, as for plib_synth_noise_sample_from.
     */
    void plib_synth_render_voice_from(float *buffer, int sample_count, int start_sample,
                                    const plib_synth_voice_t *voice, int sample_rate, bool wrap,
                                    unsigned int *noise);

    /**
     * @brief One sample of a mix as a 16-bit sample, softly limited when it is too loud.
     * @param sample The sample; 1 is full scale.
     * @return The 16-bit sample.
     */
    short plib_synth_limit_sample(float sample);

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
