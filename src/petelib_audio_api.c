/**
 * @file petelib_audio_api.c
 * @brief The sound mixer (see petelib_audio_api.h).
 *
 * `mix` runs on the audio device's thread.  One mutex guards everything, and
 * nothing slow happens while it is held.
 */

#include <ctype.h>
#include <math.h>

#include "raylib.h"
#include "petelib_audio_api.h"
#include "petelib_internal.h"
#include "petelib_os.h"

#define DEFAULT_VOICES 64
#define MAX_VOICES 256
#define BLOCK_FRAMES 256
#define SHORT_FADE_SECONDS 0.005f /**< changes without one would click */
#define MAX_GAIN 4.0f
#define MIN_PITCH 0.01f
#define MAX_PITCH 16.0f
#define LIMIT_START 0.8f /**< quieter samples pass unchanged */
#define MAX_RATE 768000

/** @brief A value that moves to a target in a straight line. */
typedef struct ramp_s
{
    float value;
    float target;
    float step; /**< per frame, 0 or more */
} ramp_t;

typedef struct voice_s
{
    const plib_audio_sound_t *sound; /**< NULL when free */
    double position;                 /**< in the sound's frames */
    double pitch;
    ramp_t gain;
    ramp_t pan;
    uint32_t generation;
    uint32_t age; /**< counts up; the lowest is the oldest */
    int32_t group;
    int32_t priority;
    bool is_looping;
    bool is_stopping; /**< free once silent */
} voice_t;

struct plib_audio_sound_s
{
    plib_audio_sound_t *next;
    int32_t frame_count;
    int32_t channel_count;
    int32_t sample_rate;
    int16_t samples[1]; /**< frame_count * channel_count */
};

struct plib_audio_s
{
    const plib_core_api_t *core;
    plib_os_mutex_t mutex;
    plib_audio_sound_t *sounds;
    voice_t *voices;
    int32_t voice_count;
    uint32_t next_age;
    ramp_t group_gain[PLIB_AUDIO_MAX_GROUPS];
    ramp_t group_pause[PLIB_AUDIO_MAX_GROUPS]; /**< 1 playing, 0 paused */
    AudioStream stream;
    bool has_stream;
};

static plib_audio_t *device_mixer = NULL; /**< raylib's callback has no user pointer */

/* ========================================================================== */
/* Mixing                                                                     */
/* ========================================================================== */

static float clamp(const float value, const float low, const float high)
{
    return (value < low) ? low : ((value > high) ? high : value);
}

/** @brief A number the caller can't break anything with. */
static float make_safe(const float value, const float low, const float high, const float otherwise)
{
    return isfinite(value) ? clamp(value, low, high) : otherwise;
}

static void set_ramp(ramp_t *const ramp, const float target, const float seconds)
{
    const float safe_seconds = make_safe(seconds, SHORT_FADE_SECONDS, 3600.0f, SHORT_FADE_SECONDS);

    ramp->target = target;
    ramp->step = fabsf(target - ramp->value) / (safe_seconds * (float)PLIB_AUDIO_SAMPLE_RATE);
}

static float advance_ramp(ramp_t *const ramp)
{
    if (ramp->value < ramp->target)
    {
        ramp->value = fminf(ramp->value + ramp->step, ramp->target);
    }
    else if (ramp->value > ramp->target)
    {
        ramp->value = fmaxf(ramp->value - ramp->step, ramp->target);
    }

    return ramp->value;
}

static void free_voice(voice_t *const voice)
{
    voice->sound = NULL;
    voice->generation = (voice->generation >= 0xFFFFFFu) ? 1 : voice->generation + 1;
}

/** @brief One channel between two frames. */
static float read_sample(const plib_audio_sound_t *const sound, const double position, const int32_t channel, const bool is_looping)
{
    const int32_t frame = (int32_t)position;
    const float fraction = (float)(position - (double)frame);
    int32_t next = frame + 1;

    if (next >= sound->frame_count)
    {
        next = is_looping ? 0 : frame;
    }

    const float first = (float)sound->samples[frame * sound->channel_count + channel];
    const float second = (float)sound->samples[next * sound->channel_count + channel];

    return (first + (second - first) * fraction) / 32768.0f;
}

static void mix_voice(voice_t *const voice, const float *const group_gains, const float *const pauses, float *const samples, const int32_t frame_count)
{
    const plib_audio_sound_t *const sound = voice->sound;
    const double step = voice->pitch * (double)sound->sample_rate / (double)PLIB_AUDIO_SAMPLE_RATE;
    const double length = (double)sound->frame_count;

    for (int32_t frame = 0; frame < frame_count; ++frame)
    {
        if (pauses[frame] <= 0.0f)
        {
            continue;
        }

        const float pan = advance_ramp(&voice->pan);
        const float gain = advance_ramp(&voice->gain) * group_gains[frame];

        if (voice->is_stopping && voice->gain.value <= 0.0f)
        {
            free_voice(voice);
            return;
        }

        const float left = read_sample(sound, voice->position, 0, voice->is_looping);
        const float right = (sound->channel_count == 2) ? read_sample(sound, voice->position, 1, voice->is_looping) : left;

        samples[frame * 2] += left * gain * fminf(1.0f, 1.0f - pan);
        samples[frame * 2 + 1] += right * gain * fminf(1.0f, 1.0f + pan);

        voice->position += step;

        if (voice->position >= length)
        {
            if (!voice->is_looping)
            {
                free_voice(voice);
                return;
            }

            voice->position = fmod(voice->position, length);
        }
    }
}

/** @brief Bends loud samples so that the sum of many sounds never cracks. */
static float limit_sample(const float sample)
{
    const float size = fabsf(sample);

    if (size <= LIMIT_START)
    {
        return sample;
    }

    const float room = 1.0f - LIMIT_START;

    return copysignf(LIMIT_START + room * tanhf((size - LIMIT_START) / room), sample);
}

static void mix_block(plib_audio_t *const mixer, float *const samples, const int32_t frame_count)
{
    float gains[PLIB_AUDIO_MAX_GROUPS][BLOCK_FRAMES];
    float pauses[PLIB_AUDIO_MAX_GROUPS][BLOCK_FRAMES];

    memset(samples, 0, (size_t)frame_count * 2 * sizeof(*samples));

    /* The master group is first, so the others can include it. */
    for (int32_t group = 0; group < PLIB_AUDIO_MAX_GROUPS; ++group)
    {
        for (int32_t frame = 0; frame < frame_count; ++frame)
        {
            const float pause = advance_ramp(&mixer->group_pause[group]);

            gains[group][frame] = advance_ramp(&mixer->group_gain[group]) * pause;
            pauses[group][frame] = pause;

            if (group != PLIB_AUDIO_MASTER)
            {
                gains[group][frame] *= gains[PLIB_AUDIO_MASTER][frame];
                pauses[group][frame] *= pauses[PLIB_AUDIO_MASTER][frame];
            }
        }
    }

    for (int32_t index = 0; index < mixer->voice_count; ++index)
    {
        voice_t *const voice = &mixer->voices[index];

        if (voice->sound != NULL)
        {
            mix_voice(voice, gains[voice->group], pauses[voice->group], samples, frame_count);
        }
    }

    for (int32_t index = 0; index < frame_count * 2; ++index)
    {
        samples[index] = limit_sample(samples[index]);
    }
}

static void mix(plib_audio_t *const mixer, float *const out_samples, const int32_t frame_count)
{
    if (mixer == NULL || out_samples == NULL)
    {
        return;
    }

    for (int32_t done = 0; done < frame_count; done += BLOCK_FRAMES)
    {
        const int32_t left = frame_count - done;

        plib_os_mutex_lock(&mixer->mutex);
        mix_block(mixer, out_samples + done * 2, (left < BLOCK_FRAMES) ? left : BLOCK_FRAMES);
        plib_os_mutex_unlock(&mixer->mutex);
    }
}

/* ========================================================================== */
/* Mixer and device                                                           */
/* ========================================================================== */

static plib_result_t create(const plib_core_api_t *const core, const plib_audio_config_t *const given_config, plib_audio_t **const out_mixer)
{
    static const plib_audio_config_t defaults = { .struct_size = sizeof(defaults) };
    const plib_audio_config_t *const config = (given_config != NULL) ? given_config : &defaults;

    if (out_mixer != NULL)
    {
        *out_mixer = NULL;
    }

    if (core == NULL || out_mixer == NULL || config->struct_size < sizeof(*config) || config->max_voices < 0 || config->max_voices > MAX_VOICES)
    {
        return plib_internal_bad_call(core, PLIB_AUDIO_API_NAME, "create: a pointer is NULL, or max_voices is out of range");
    }

    const int32_t voice_count = (config->max_voices > 0) ? config->max_voices : DEFAULT_VOICES;
    plib_audio_t *const mixer = (plib_audio_t *)plib_internal_allocate(core, PLIB_AUDIO_API_NAME, sizeof(*mixer));
    voice_t *const voices = (voice_t *)plib_internal_allocate(core, PLIB_AUDIO_API_NAME, (size_t)voice_count * sizeof(*voices));

    if (mixer == NULL || voices == NULL)
    {
        core->release(voices);
        core->release(mixer);
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    for (int32_t index = 0; index < voice_count; ++index)
    {
        voices[index].generation = 1;
    }

    for (int32_t group = 0; group < PLIB_AUDIO_MAX_GROUPS; ++group)
    {
        mixer->group_gain[group] = (ramp_t){ 1.0f, 1.0f, 0.0f };
        mixer->group_pause[group] = (ramp_t){ 1.0f, 1.0f, 0.0f };
    }

    mixer->core = core;
    mixer->voices = voices;
    mixer->voice_count = voice_count;
    plib_os_mutex_init(&mixer->mutex);

    *out_mixer = mixer;
    return PLIB_OK;
}

static void close_device(plib_audio_t *const mixer)
{
    if (mixer != NULL && mixer->has_stream)
    {
        UnloadAudioStream(mixer->stream); /* waits for the callback */

        mixer->has_stream = false;
        device_mixer = NULL;
    }
}

static void destroy(plib_audio_t *const mixer)
{
    if (mixer == NULL)
    {
        return;
    }

    close_device(mixer);

    while (mixer->sounds != NULL)
    {
        plib_audio_sound_t *const sound = mixer->sounds;

        mixer->sounds = sound->next;
        mixer->core->release(sound);
    }

    plib_os_mutex_destroy(&mixer->mutex);
    mixer->core->release(mixer->voices);
    mixer->core->release(mixer);
}

static void fill_device(void *const buffer, const unsigned int frame_count)
{
    mix(device_mixer, (float *)buffer, (int32_t)frame_count);
}

static plib_result_t open_device(plib_audio_t *const mixer)
{
    if (mixer == NULL || device_mixer != NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (!IsAudioDeviceReady())
    {
        return PLIB_ERROR_WOULD_BLOCK;
    }

    mixer->stream = LoadAudioStream(PLIB_AUDIO_SAMPLE_RATE, 32, 2);

    if (!IsAudioStreamValid(mixer->stream))
    {
        return PLIB_ERROR_PLATFORM;
    }

    device_mixer = mixer;
    mixer->has_stream = true;

    SetAudioStreamCallback(mixer->stream, fill_device);
    PlayAudioStream(mixer->stream);
    return PLIB_OK;
}

/* ========================================================================== */
/* Sounds                                                                     */
/* ========================================================================== */

static plib_result_t sound_create(plib_audio_t *const mixer, const plib_audio_samples_t *const samples, plib_audio_sound_t **const out_sound)
{
    if (out_sound != NULL)
    {
        *out_sound = NULL;
    }

    if (mixer == NULL || samples == NULL || out_sound == NULL || samples->struct_size < sizeof(*samples) || samples->samples == NULL || samples->frame_count <= 0 || samples->channel_count < 1 || samples->channel_count > 2 || samples->sample_rate <= 0 || samples->sample_rate > MAX_RATE)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    /* The mixer counts numbers, not frames, in an int32_t. */
    if (samples->frame_count > INT32_MAX / 4)
    {
        return PLIB_ERROR_CAPACITY;
    }

    const size_t size = (size_t)samples->frame_count * (size_t)samples->channel_count * sizeof(int16_t);
    plib_audio_sound_t *const sound = (plib_audio_sound_t *)plib_internal_allocate(mixer->core, PLIB_AUDIO_API_NAME, sizeof(*sound) + size);

    if (sound == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    sound->frame_count = samples->frame_count;
    sound->channel_count = samples->channel_count;
    sound->sample_rate = samples->sample_rate;
    memcpy(sound->samples, samples->samples, size);

    plib_os_mutex_lock(&mixer->mutex);

    sound->next = mixer->sounds;
    mixer->sounds = sound;

    plib_os_mutex_unlock(&mixer->mutex);

    *out_sound = sound;
    return PLIB_OK;
}

static plib_result_t sound_decode(plib_audio_t *const mixer, const char *const extension, const void *const data, const size_t size, plib_audio_sound_t **const out_sound)
{
    char lower[8] = "";

    if (out_sound != NULL)
    {
        *out_sound = NULL;
    }

    if (mixer == NULL || extension == NULL || data == NULL || out_sound == NULL || size == 0 || size > INT32_MAX)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    for (size_t index = 0; index + 1 < sizeof(lower) && extension[index] != '\0'; ++index)
    {
        lower[index] = (char)tolower((unsigned char)extension[index]);
    }

    Wave wave = LoadWaveFromMemory(lower, (const unsigned char *)data, (int)size);

    if (wave.data == NULL || wave.frameCount == 0 || wave.frameCount > INT32_MAX || wave.channels == 0 || wave.sampleRate == 0 || wave.sampleRate > MAX_RATE)
    {
        UnloadWave(wave);
        return PLIB_ERROR_CORRUPT_DATA;
    }

    if (wave.sampleSize != 16 || wave.channels > 2)
    {
        WaveFormat(&wave, (int)wave.sampleRate, 16, (wave.channels > 2) ? 2 : (int)wave.channels);
    }

    const plib_audio_samples_t samples = {
        .struct_size = sizeof(samples),
        .samples = (const int16_t *)wave.data,
        .frame_count = (int32_t)wave.frameCount,
        .channel_count = (int32_t)wave.channels,
        .sample_rate = (int32_t)wave.sampleRate,
    };
    const plib_result_t result = sound_create(mixer, &samples, out_sound);

    UnloadWave(wave);
    return result;
}

static void sound_destroy(plib_audio_t *const mixer, plib_audio_sound_t *const sound)
{
    if (mixer == NULL || sound == NULL)
    {
        return;
    }

    plib_os_mutex_lock(&mixer->mutex);

    for (int32_t index = 0; index < mixer->voice_count; ++index)
    {
        if (mixer->voices[index].sound == sound)
        {
            free_voice(&mixer->voices[index]);
        }
    }

    for (plib_audio_sound_t **link = &mixer->sounds; *link != NULL; link = &(*link)->next)
    {
        if (*link == sound)
        {
            *link = sound->next;
            break;
        }
    }

    plib_os_mutex_unlock(&mixer->mutex);
    mixer->core->release(sound);
}

static float sound_get_seconds(const plib_audio_sound_t *const sound)
{
    return (sound != NULL) ? (float)sound->frame_count / (float)sound->sample_rate : 0.0f;
}

/* ========================================================================== */
/* Voices                                                                     */
/* ========================================================================== */

/** @brief The voice, or NULL if it has ended.  Call with the mutex held. */
static voice_t *find_voice(const plib_audio_t *const mixer, const plib_audio_voice_t voice)
{
    const uint32_t index = voice & 0xFFu;

    if (index >= (uint32_t)mixer->voice_count || mixer->voices[index].sound == NULL || mixer->voices[index].generation != voice >> 8)
    {
        return NULL;
    }

    return &mixer->voices[index];
}

/** @brief Is `left` a better one to give up than `right`?  Ages may wrap around. */
static bool is_less_important(const voice_t *const left, const voice_t *const right)
{
    if (left->priority != right->priority)
    {
        return left->priority < right->priority;
    }

    return (int32_t)(left->age - right->age) < 0;
}

/** @brief A free voice, or one that may be cut off, or NULL. */
static voice_t *take_voice(plib_audio_t *const mixer, const int32_t priority)
{
    voice_t *worst = NULL;

    for (int32_t index = 0; index < mixer->voice_count; ++index)
    {
        voice_t *const voice = &mixer->voices[index];

        if (voice->sound == NULL)
        {
            return voice;
        }

        if (voice->priority <= priority && (worst == NULL || is_less_important(voice, worst)))
        {
            worst = voice;
        }
    }

    if (worst != NULL)
    {
        free_voice(worst);
    }

    return worst;
}

static void stop_voice(voice_t *const voice, const float fade_seconds)
{
    voice->is_stopping = true;
    set_ramp(&voice->gain, 0.0f, fade_seconds);
}

static void limit_overlap(plib_audio_t *const mixer, const plib_audio_sound_t *const sound, const int32_t max_overlap)
{
    for (;;)
    {
        voice_t *oldest = NULL;
        int32_t count = 0;

        for (int32_t index = 0; index < mixer->voice_count; ++index)
        {
            voice_t *const voice = &mixer->voices[index];

            if (voice->sound == sound && !voice->is_stopping)
            {
                count += 1;

                if (oldest == NULL || (int32_t)(voice->age - oldest->age) < 0)
                {
                    oldest = voice;
                }
            }
        }

        if (count < max_overlap || oldest == NULL)
        {
            return;
        }

        stop_voice(oldest, 0.0f);
    }
}

static plib_result_t play_sound(plib_audio_t *const mixer, const plib_audio_play_t *const play, plib_audio_voice_t *const out_voice)
{
    if (out_voice != NULL)
    {
        *out_voice = PLIB_AUDIO_NO_VOICE;
    }

    if (mixer == NULL || play == NULL || play->struct_size < sizeof(*play) || play->sound == NULL || play->group < 0 || play->group >= PLIB_AUDIO_MAX_GROUPS)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const float volume = (play->volume == 0.0f) ? 1.0f : make_safe(play->volume, 0.0f, MAX_GAIN, 1.0f);
    const float pan = make_safe(play->pan, -1.0f, 1.0f, 0.0f);

    plib_os_mutex_lock(&mixer->mutex);

    if (play->max_overlap > 0)
    {
        limit_overlap(mixer, play->sound, play->max_overlap);
    }

    voice_t *const voice = take_voice(mixer, play->priority);

    if (voice != NULL)
    {
        voice->sound = play->sound;
        voice->position = 0.0;
        voice->pitch = (play->pitch == 0.0f) ? 1.0 : (double)make_safe(play->pitch, MIN_PITCH, MAX_PITCH, 1.0f);
        voice->pan = (ramp_t){ pan, pan, 0.0f };
        voice->gain = (ramp_t){ volume, volume, 0.0f };
        voice->group = play->group;
        voice->priority = play->priority;
        voice->is_looping = play->is_looping;
        voice->is_stopping = false;
        voice->age = mixer->next_age++;

        if (play->fade_in_seconds > 0.0f)
        {
            voice->gain.value = 0.0f;
            set_ramp(&voice->gain, volume, play->fade_in_seconds);
        }

        if (out_voice != NULL)
        {
            *out_voice = (voice->generation << 8) | (uint32_t)(voice - mixer->voices);
        }
    }

    plib_os_mutex_unlock(&mixer->mutex);
    return (voice != NULL) ? PLIB_OK : PLIB_ERROR_CAPACITY;
}

static void stop(plib_audio_t *const mixer, const plib_audio_voice_t id, const float fade_seconds)
{
    if (mixer == NULL)
    {
        return;
    }

    plib_os_mutex_lock(&mixer->mutex);

    voice_t *const voice = find_voice(mixer, id);

    if (voice != NULL)
    {
        stop_voice(voice, fade_seconds);
    }

    plib_os_mutex_unlock(&mixer->mutex);
}

static bool is_group(const plib_audio_t *const mixer, const int32_t group)
{
    return mixer != NULL && group >= 0 && group < PLIB_AUDIO_MAX_GROUPS;
}

static void stop_group(plib_audio_t *const mixer, const int32_t group, const float fade_seconds)
{
    if (!is_group(mixer, group))
    {
        return;
    }

    plib_os_mutex_lock(&mixer->mutex);

    for (int32_t index = 0; index < mixer->voice_count; ++index)
    {
        voice_t *const voice = &mixer->voices[index];

        if (voice->sound != NULL && (group == PLIB_AUDIO_MASTER || voice->group == group))
        {
            stop_voice(voice, fade_seconds);
        }
    }

    plib_os_mutex_unlock(&mixer->mutex);
}

static bool is_playing(plib_audio_t *const mixer, const plib_audio_voice_t voice)
{
    if (mixer == NULL)
    {
        return false;
    }

    plib_os_mutex_lock(&mixer->mutex);

    const bool is_found = find_voice(mixer, voice) != NULL;

    plib_os_mutex_unlock(&mixer->mutex);
    return is_found;
}

static void set_volume(plib_audio_t *const mixer, const plib_audio_voice_t id, const float volume, const float fade_seconds)
{
    if (mixer == NULL)
    {
        return;
    }

    plib_os_mutex_lock(&mixer->mutex);

    voice_t *const voice = find_voice(mixer, id);

    if (voice != NULL && !voice->is_stopping)
    {
        set_ramp(&voice->gain, make_safe(volume, 0.0f, MAX_GAIN, 1.0f), fade_seconds);
    }

    plib_os_mutex_unlock(&mixer->mutex);
}

static void set_pan(plib_audio_t *const mixer, const plib_audio_voice_t id, const float pan)
{
    if (mixer == NULL)
    {
        return;
    }

    plib_os_mutex_lock(&mixer->mutex);

    voice_t *const voice = find_voice(mixer, id);

    if (voice != NULL)
    {
        set_ramp(&voice->pan, make_safe(pan, -1.0f, 1.0f, 0.0f), 0.0f);
    }

    plib_os_mutex_unlock(&mixer->mutex);
}

static void set_pitch(plib_audio_t *const mixer, const plib_audio_voice_t id, const float pitch)
{
    if (mixer == NULL)
    {
        return;
    }

    plib_os_mutex_lock(&mixer->mutex);

    voice_t *const voice = find_voice(mixer, id);

    if (voice != NULL)
    {
        voice->pitch = (double)make_safe(pitch, MIN_PITCH, MAX_PITCH, 1.0f);
    }

    plib_os_mutex_unlock(&mixer->mutex);
}

/* ========================================================================== */
/* Groups                                                                     */
/* ========================================================================== */

static void set_group_volume(plib_audio_t *const mixer, const int32_t group, const float volume, const float fade_seconds)
{
    if (is_group(mixer, group))
    {
        plib_os_mutex_lock(&mixer->mutex);
        set_ramp(&mixer->group_gain[group], make_safe(volume, 0.0f, MAX_GAIN, 1.0f), fade_seconds);
        plib_os_mutex_unlock(&mixer->mutex);
    }
}

static float get_group_volume(plib_audio_t *const mixer, const int32_t group)
{
    if (!is_group(mixer, group))
    {
        return 0.0f;
    }

    plib_os_mutex_lock(&mixer->mutex);

    const float volume = mixer->group_gain[group].target;

    plib_os_mutex_unlock(&mixer->mutex);
    return volume;
}

static void set_group_paused(plib_audio_t *const mixer, const int32_t group, const bool is_paused)
{
    if (is_group(mixer, group))
    {
        plib_os_mutex_lock(&mixer->mutex);
        set_ramp(&mixer->group_pause[group], is_paused ? 0.0f : 1.0f, 0.0f);
        plib_os_mutex_unlock(&mixer->mutex);
    }
}

static const plib_audio_api_t audio_api = {
    .struct_size = sizeof(plib_audio_api_t),
    .create = create,
    .destroy = destroy,
    .open_device = open_device,
    .close_device = close_device,
    .mix = mix,
    .sound_create = sound_create,
    .sound_decode = sound_decode,
    .sound_destroy = sound_destroy,
    .sound_get_seconds = sound_get_seconds,
    .play = play_sound,
    .stop = stop,
    .stop_group = stop_group,
    .is_playing = is_playing,
    .set_volume = set_volume,
    .set_pan = set_pan,
    .set_pitch = set_pitch,
    .set_group_volume = set_group_volume,
    .get_group_volume = get_group_volume,
    .set_group_paused = set_group_paused,
};

PLIB_INTERNAL_DEFINE_PLUGIN(audio, AUDIO, audio_api, NULL, 0)
