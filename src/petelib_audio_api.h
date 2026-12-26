/**
 * @file petelib_audio_api.h
 * @brief A sound mixer, as a function table.
 *
 * Plays many sounds at once, in groups with their own volume, with fades, a
 * limit on how often one sound overlaps, and seamless loops.  Music is a
 * looping sound: to change it, stop the old one and play the new one with the
 * same fade time.
 *
 * Sounds are kept decoded, about 10 MB for a minute of stereo music.  Decode
 * large ones in a job (see petelib_assets_api.h).
 *
 * @par Threads
 * Any thread, except `create`, `destroy`, `open_device` and `close_device`:
 * main thread only.  The device mixes on a thread of its own.
 *
 * @par Reloading
 * The mixer holds no pointers into your plugin.  Sounds play on through a
 * reload.
 */

#ifndef PETELIB_AUDIO_API_H
#define PETELIB_AUDIO_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_AUDIO_API_NAME "plib.audio"
#define PLIB_AUDIO_API_MAJOR 1
#define PLIB_AUDIO_API_MINOR 0

#define PLIB_AUDIO_MAX_GROUPS 8
#define PLIB_AUDIO_MASTER 0    /**< the group that everything goes through */
#define PLIB_AUDIO_NO_VOICE 0u /**< not a voice */
#define PLIB_AUDIO_SAMPLE_RATE 48000

    typedef struct plib_audio_s plib_audio_t;
    typedef struct plib_audio_sound_s plib_audio_sound_t;
    typedef uint32_t plib_audio_voice_t; /**< one sound being played; stays valid but silent after it ends */

    typedef struct plib_audio_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_audio_config_t) */
        int32_t max_voices;   /**< sounds playing at once, up to 256; 0 for 64 */
    } plib_audio_config_t;

    /** @brief Decoded sound, for example from the synthesizer. */
    typedef struct plib_audio_samples_s
    {
        uint32_t struct_size;   /**< sizeof(plib_audio_samples_t) */
        const int16_t *samples; /**< frame_count * channel_count numbers; copied */
        int32_t frame_count;
        int32_t channel_count; /**< 1 or 2 */
        int32_t sample_rate;
    } plib_audio_samples_t;

    typedef struct plib_audio_play_s
    {
        uint32_t struct_size; /**< sizeof(plib_audio_play_t) */
        const plib_audio_sound_t *sound;
        int32_t group;  /**< 1 to PLIB_AUDIO_MAX_GROUPS - 1, or #PLIB_AUDIO_MASTER */
        float volume;   /**< 0 means 1 */
        float pitch;    /**< speed; 0 means 1 */
        float pan;      /**< -1 left, 0 middle, 1 right */
        float fade_in_seconds;
        bool is_looping;
        /** @brief When all voices are taken, the oldest one of the lowest priority stops, unless
         * they all matter more than this. */
        int32_t priority;
        /** @brief At most this many voices of this sound; the oldest one stops.  0: no limit. */
        int32_t max_overlap;
    } plib_audio_play_t;

    typedef struct plib_audio_api_s
    {
        uint32_t struct_size;
        /** @brief `config` may be NULL for the defaults. */
        plib_result_t (*create)(const plib_core_api_t *core, const plib_audio_config_t *config, plib_audio_t **out_mixer);
        /** @brief Frees the mixer and its sounds. */
        void (*destroy)(plib_audio_t *mixer);
        /**
         * @brief Sends the mix to the speakers.  Open the audio device first.  One mixer at a time.
         * @return PLIB_ERROR_WOULD_BLOCK without an audio device.  The game can go on: `mix` or
         *     nothing at all then moves the sounds.
         */
        plib_result_t (*open_device)(plib_audio_t *mixer);
        void (*close_device)(plib_audio_t *mixer);
        /** @brief Mixes the next frames, two floats each, for tests or a device of your own. */
        void (*mix)(plib_audio_t *mixer, float *out_samples, int32_t frame_count);

        plib_result_t (*sound_create)(plib_audio_t *mixer, const plib_audio_samples_t *samples, plib_audio_sound_t **out_sound);
        /** @brief Decodes a file in memory.  `extension` is ".wav", ".ogg", ".mp3", ".qoa" or ".flac"
         * (as far as raylib was built with them). */
        plib_result_t (*sound_decode)(plib_audio_t *mixer, const char *extension, const void *data, size_t size, plib_audio_sound_t **out_sound);
        /** @brief Frees a sound, and cuts it off where it is playing. */
        void (*sound_destroy)(plib_audio_t *mixer, plib_audio_sound_t *sound);
        float (*sound_get_seconds)(const plib_audio_sound_t *sound);

        /** @brief Plays a sound.  `out_voice` may be NULL.  @return PLIB_ERROR_CAPACITY when every
         * voice is taken by something more important. */
        plib_result_t (*play)(plib_audio_t *mixer, const plib_audio_play_t *play, plib_audio_voice_t *out_voice);
        void (*stop)(plib_audio_t *mixer, plib_audio_voice_t voice, float fade_seconds);
        void (*stop_group)(plib_audio_t *mixer, int32_t group, float fade_seconds); /**< #PLIB_AUDIO_MASTER: everything */
        bool (*is_playing)(plib_audio_t *mixer, plib_audio_voice_t voice);
        void (*set_volume)(plib_audio_t *mixer, plib_audio_voice_t voice, float volume, float fade_seconds);
        void (*set_pan)(plib_audio_t *mixer, plib_audio_voice_t voice, float pan);
        void (*set_pitch)(plib_audio_t *mixer, plib_audio_voice_t voice, float pitch);

        /** @brief Volume of a group, 0 to 4. */
        void (*set_group_volume)(plib_audio_t *mixer, int32_t group, float volume, float fade_seconds);
        float (*get_group_volume)(plib_audio_t *mixer, int32_t group); /**< where a fade is going */
        /** @brief Holds a group's sounds where they are, for a pause menu. */
        void (*set_group_paused)(plib_audio_t *mixer, int32_t group, bool is_paused);
    } plib_audio_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_audio_api_t *plib_audio_get_api(void);

    /** @brief The mixer as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_audio_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_AUDIO_API_H */
