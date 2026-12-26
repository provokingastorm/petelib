/**
 * @file petelib_synth_api.h
 * @brief The synthesizer's function table and types, without raylib.
 *
 * Renders procedural sounds into sample buffers.  Playing them is up to the
 * game or to petelib_synth.h.  Any thread, one thread per buffer and noise
 * stream.
 */

#ifndef PETELIB_SYNTH_API_H
#define PETELIB_SYNTH_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_SYNTH_API_NAME "plib.synth"
#define PLIB_SYNTH_API_MAJOR 1
#define PLIB_SYNTH_API_MINOR 0

#define PLIB_SYNTH_MAX_ARP_STEPS 6

    /** @brief Waveform of a voice. */
    typedef enum plib_synth_oscillator_e
    {
        PLIB_SYNTH_OSCILLATOR_SINE = 0,
        PLIB_SYNTH_OSCILLATOR_SQUARE,
        PLIB_SYNTH_OSCILLATOR_SAW,
        PLIB_SYNTH_OSCILLATOR_TRIANGLE,
        PLIB_SYNTH_OSCILLATOR_NOISE
    } plib_synth_oscillator_t;

    /** @brief Volume shape of a voice after its attack. */
    typedef enum plib_synth_envelope_e
    {
        PLIB_SYNTH_ENVELOPE_DECAY = 0, /**< fades out over the whole duration, shaped by `curve` */
        PLIB_SYNTH_ENVELOPE_HOLD /**< full volume, then a linear fade over the last quarter */
    } plib_synth_envelope_t;

    /** @brief One synthesized sound.  Times are in seconds, frequencies in Hz. */
    typedef struct plib_synth_voice_s
    {
        plib_synth_oscillator_t oscillator;         /**< waveform */
        float frequency_start;                      /**< frequency at the start */
        float frequency_end;                        /**< swept to exponentially; 0 = no sweep */
        float duration;                             /**< total length, attack included */
        float attack;                               /**< linear fade in */
        float volume;                               /**< gain; 1 = full scale */
        float lowpass;                              /**< filter strength: between 0 and 1, lower is duller; otherwise off */
        float delay;                                /**< silence before the voice starts */
        float arp_step_seconds;                     /**< time per arpeggio step */
        int arp_count;                              /**< steps used in `arp_ratios`; 0 = no arpeggio */
        float arp_ratios[PLIB_SYNTH_MAX_ARP_STEPS]; /**< frequency multiplier per step; the last one holds */
        plib_synth_envelope_t envelope;             /**< volume shape */
        float curve;                                /**< decay exponent; <= 0 means 2 */
        float vibrato_rate;                         /**< vibrato speed in Hz */
        float vibrato_depth;                        /**< vibrato size as a fraction of the frequency */
    } plib_synth_voice_t;

    /** @brief One voice to mix into a buffer. */
    typedef struct plib_synth_render_s
    {
        uint32_t struct_size; /**< sizeof(plib_synth_render_t) */
        const plib_synth_voice_t *voice;
        int32_t sample_rate;
        int32_t start_sample; /**< where the voice starts in the buffer */
        bool is_looping;      /**< wraps the voice's tail around, for music */
        uint32_t *noise;      /**< the caller's noise stream; start it with any seed */
    } plib_synth_render_t;

    typedef struct plib_synth_api_s
    {
        uint32_t struct_size;
        /** @brief Adds a voice to a mono mix. */
        plib_result_t (*render_voice)(float *samples, int32_t sample_count, const plib_synth_render_t *render);
        /** @brief The next sample of a noise stream, -1 .. 1.  0 when `noise` is NULL. */
        float (*get_noise)(uint32_t *noise);
        /** @brief Turns a mix into 16-bit samples, softly limiting what is too loud. */
        plib_result_t (*convert_to_16_bit)(const float *samples, int32_t sample_count, int16_t *out_samples);
    } plib_synth_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_synth_api_t *plib_synth_get_api(void);

    /** @brief The synthesizer as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_synth_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_SYNTH_API_H */
