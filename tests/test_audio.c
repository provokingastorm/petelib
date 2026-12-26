/**
 * @file test_audio.c
 * @brief Checks the mix itself, sample by sample, without a sound card.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "petelib_audio_api.h"

#include "check.h"

static int checks_run = 0;
static int checks_failed = 0;

static size_t get_blocks(void)
{
    plib_core_memory_stats_t stats;

    plib_core_get_memory_stats(&stats, NULL);
    return stats.blocks;
}

#define RATE PLIB_AUDIO_SAMPLE_RATE

static const plib_audio_api_t *audio = NULL;
static float output[RATE * 2]; /**< up to a second */

/** @brief Mixes and returns the loudest sample of one side. */
static float mix_peak(plib_audio_t *const mixer, const int32_t frame_count, const int side)
{
    float peak = 0.0f;

    audio->mix(mixer, output, frame_count);

    for (int32_t frame = 0; frame < frame_count; ++frame)
    {
        peak = fmaxf(peak, fabsf(output[frame * 2 + side]));
    }

    return peak;
}

static bool is_near(const float value, const float expected)
{
    return fabsf(value - expected) < 0.002f;
}

static plib_audio_t *create_mixer(const int32_t max_voices)
{
    const plib_audio_config_t config = { .struct_size = sizeof(config), .max_voices = max_voices };
    plib_audio_t *mixer = NULL;

    CHECK(audio->create(plib_core_get_api(), &config, &mixer) == PLIB_OK);
    return mixer;
}

/** @brief A sound with one value for all its samples. */
static plib_audio_sound_t *create_flat(plib_audio_t *const mixer, const float value, const int32_t frame_count, const int32_t sample_rate)
{
    int16_t *const samples = (int16_t *)malloc((size_t)frame_count * sizeof(int16_t));
    plib_audio_sound_t *sound = NULL;

    for (int32_t index = 0; index < frame_count; ++index)
    {
        samples[index] = (int16_t)(value * 32767.0f);
    }

    const plib_audio_samples_t data = { .struct_size = sizeof(data), .samples = samples, .frame_count = frame_count, .channel_count = 1, .sample_rate = sample_rate };

    CHECK(audio->sound_create(mixer, &data, &sound) == PLIB_OK);
    free(samples);
    return sound;
}

static plib_audio_voice_t play(plib_audio_t *const mixer, plib_audio_play_t config)
{
    plib_audio_voice_t voice = PLIB_AUDIO_NO_VOICE;

    config.struct_size = sizeof(config);
    audio->play(mixer, &config, &voice);
    return voice;
}

static void test_volume(void)
{
    plib_audio_t *const mixer = create_mixer(0);
    const plib_audio_sound_t *const sound = create_flat(mixer, 0.5f, RATE, RATE);

    CHECK(mix_peak(mixer, 1000, 0) == 0.0f);

    plib_audio_voice_t voice = play(mixer, (plib_audio_play_t){ .sound = sound, .group = 1 });

    CHECK(is_near(mix_peak(mixer, 100, 0), 0.5f) && is_near(mix_peak(mixer, 100, 1), 0.5f));

    /* Groups multiply, and the master counts for all. */
    audio->set_group_volume(mixer, 1, 0.5f, 0.0f);
    audio->set_group_volume(mixer, PLIB_AUDIO_MASTER, 0.5f, 0.0f);
    audio->mix(mixer, output, 1000);
    CHECK(is_near(mix_peak(mixer, 100, 0), 0.125f) && audio->get_group_volume(mixer, 1) == 0.5f);
    audio->set_group_volume(mixer, 1, 1.0f, 0.0f);
    audio->set_group_volume(mixer, PLIB_AUDIO_MASTER, 1.0f, 0.0f);

    audio->set_pan(mixer, voice, 1.0f);
    audio->mix(mixer, output, 1000);
    CHECK(is_near(mix_peak(mixer, 100, 0), 0.0f) && is_near(mix_peak(mixer, 100, 1), 0.5f));

    /* It ends by itself. */
    audio->mix(mixer, output, RATE);
    CHECK(!audio->is_playing(mixer, voice) && mix_peak(mixer, 100, 1) == 0.0f);

    /* Many loud sounds are limited, never cut. */
    for (int index = 0; index < 20; ++index)
    {
        voice = play(mixer, (plib_audio_play_t){ .sound = sound });
    }

    const float peak = mix_peak(mixer, 100, 0);

    CHECK(peak > 0.9f && peak <= 1.0f);
    audio->destroy(mixer);
}

static void test_fades(void)
{
    plib_audio_t *const mixer = create_mixer(0);
    const plib_audio_sound_t *const sound = create_flat(mixer, 0.5f, 4800, RATE);
    const plib_audio_voice_t voice = play(mixer, (plib_audio_play_t){ .sound = sound, .is_looping = true, .fade_in_seconds = 0.1f });

    audio->mix(mixer, output, 2400);
    CHECK(is_near(output[2399 * 2], 0.25f) && output[0] < 0.01f);
    audio->mix(mixer, output, 9600);
    CHECK(is_near(output[9599 * 2], 0.5f));

    audio->stop(mixer, voice, 0.1f);
    audio->mix(mixer, output, 2400);
    CHECK(is_near(output[2399 * 2], 0.25f) && audio->is_playing(mixer, voice));
    audio->mix(mixer, output, 2500);
    CHECK(!audio->is_playing(mixer, voice));

    /* Nothing jumps, even without a fade. */
    const plib_audio_voice_t second = play(mixer, (plib_audio_play_t){ .sound = sound, .is_looping = true });

    audio->mix(mixer, output, 100);

    float last = output[99 * 2];
    float biggest_step = 0.0f;

    audio->stop(mixer, second, 0.0f);
    audio->mix(mixer, output, 1000);

    for (int frame = 0; frame < 1000; ++frame)
    {
        biggest_step = fmaxf(biggest_step, fabsf(output[frame * 2] - last));
        last = output[frame * 2];
    }

    CHECK(biggest_step < 0.01f && last == 0.0f);
    audio->destroy(mixer);
}

/** @brief A loop of whole sine waves has no gap or jump where it starts again. */
static void test_loop(void)
{
    plib_audio_t *const mixer = create_mixer(0);
    int16_t samples[441];
    plib_audio_sound_t *sound = NULL;
    float biggest_step = 0.0f;

    for (int index = 0; index < 441; ++index)
    {
        samples[index] = (int16_t)(16000.0 * sin(2.0 * 3.14159265358979 * index / 441.0));
    }

    const plib_audio_samples_t data = { .struct_size = sizeof(data), .samples = samples, .frame_count = 441, .channel_count = 1, .sample_rate = 44100 };

    CHECK(audio->sound_create(mixer, &data, &sound) == PLIB_OK && is_near(audio->sound_get_seconds(sound), 0.01f));

    const plib_audio_voice_t voice = play(mixer, (plib_audio_play_t){ .sound = sound, .is_looping = true });

    audio->mix(mixer, output, RATE);

    for (int frame = 1; frame < RATE; ++frame)
    {
        biggest_step = fmaxf(biggest_step, fabsf(output[frame * 2] - output[frame * 2 - 2]));
    }

    CHECK(audio->is_playing(mixer, voice) && biggest_step < 0.0068f);

    /* 100 waves in a second: the rate is converted. */
    int crossings = 0;

    for (int frame = 1; frame < RATE; ++frame)
    {
        crossings += output[frame * 2 - 2] < 0.0f && output[frame * 2] >= 0.0f;
    }

    CHECK(crossings >= 99 && crossings <= 100);
    audio->set_pitch(mixer, voice, 2.0f);
    audio->mix(mixer, output, RATE);
    crossings = 0;

    for (int frame = 1; frame < RATE; ++frame)
    {
        crossings += output[frame * 2 - 2] < 0.0f && output[frame * 2] >= 0.0f;
    }

    CHECK(crossings >= 199 && crossings <= 201);
    audio->stop(mixer, voice, 0.0f);
    audio->mix(mixer, output, 1000);

    /* A loop that does not end on a whole output sample keeps its exact length: 44100 / 37 waves. */
    for (int index = 0; index < 37; ++index)
    {
        samples[index] = (int16_t)(16000.0 * sin(2.0 * 3.14159265358979 * index / 37.0));
    }

    const plib_audio_samples_t short_data = { .struct_size = sizeof(short_data), .samples = samples, .frame_count = 37, .channel_count = 1, .sample_rate = 44100 };

    CHECK(audio->sound_create(mixer, &short_data, &sound) == PLIB_OK);
    play(mixer, (plib_audio_play_t){ .sound = sound, .is_looping = true });
    audio->mix(mixer, output, RATE);
    crossings = 0;

    for (int frame = 1; frame < RATE; ++frame)
    {
        crossings += output[frame * 2 - 2] < 0.0f && output[frame * 2] >= 0.0f;
    }

    CHECK(crossings >= 1190 && crossings <= 1192);
    audio->destroy(mixer);
}

static void test_voices(void)
{
    plib_audio_t *const mixer = create_mixer(3);
    plib_audio_sound_t *const sound = create_flat(mixer, 0.1f, RATE, RATE);
    const plib_audio_voice_t important = play(mixer, (plib_audio_play_t){ .sound = sound, .priority = 5 });
    const plib_audio_voice_t oldest = play(mixer, (plib_audio_play_t){ .sound = sound, .priority = 1 });
    const plib_audio_voice_t newer = play(mixer, (plib_audio_play_t){ .sound = sound, .priority = 1 });

    CHECK(play(mixer, (plib_audio_play_t){ .sound = sound, .priority = 0 }) == PLIB_AUDIO_NO_VOICE);

    const plib_audio_voice_t next = play(mixer, (plib_audio_play_t){ .sound = sound, .priority = 1 });

    CHECK(audio->is_playing(mixer, important) && !audio->is_playing(mixer, oldest) && audio->is_playing(mixer, newer) && audio->is_playing(mixer, next));

    /* An old id must not control the voice that took its place. */
    audio->stop(mixer, oldest, 0.0f);
    audio->mix(mixer, output, 1000);
    CHECK(audio->is_playing(mixer, next));

    audio->stop_group(mixer, PLIB_AUDIO_MASTER, 0.0f);
    audio->mix(mixer, output, 1000);
    CHECK(!audio->is_playing(mixer, important));

    /* At most two of this sound. */
    const plib_audio_voice_t first = play(mixer, (plib_audio_play_t){ .sound = sound, .max_overlap = 2 });

    play(mixer, (plib_audio_play_t){ .sound = sound, .max_overlap = 2 });
    play(mixer, (plib_audio_play_t){ .sound = sound, .max_overlap = 2 });
    audio->mix(mixer, output, 1000);
    CHECK(!audio->is_playing(mixer, first) && is_near(mix_peak(mixer, 10, 0), 0.2f));

    /* A sound can go while it plays. */
    audio->sound_destroy(mixer, sound);
    CHECK(mix_peak(mixer, 100, 0) == 0.0f);
    audio->destroy(mixer);
}

static void test_pause(void)
{
    plib_audio_t *const mixer = create_mixer(0);
    const plib_audio_sound_t *const sound = create_flat(mixer, 0.5f, 4800, RATE);
    const plib_audio_voice_t effect = play(mixer, (plib_audio_play_t){ .sound = sound, .group = 1 });

    audio->set_group_paused(mixer, 1, true);
    audio->mix(mixer, output, RATE);
    CHECK(audio->is_playing(mixer, effect) && mix_peak(mixer, 100, 0) == 0.0f);
    audio->set_group_paused(mixer, 1, false);
    audio->mix(mixer, output, 1000);
    CHECK(is_near(output[999 * 2], 0.5f));
    audio->mix(mixer, output, 4800);
    CHECK(!audio->is_playing(mixer, effect));
    audio->destroy(mixer);
}

static void test_bad_calls(void)
{
    plib_audio_t *const mixer = create_mixer(0);
    const int16_t samples[4] = { 0, 0, 0, 0 };
    plib_audio_samples_t data = { .struct_size = sizeof(data), .samples = samples, .frame_count = 2, .channel_count = 3, .sample_rate = RATE };
    plib_audio_sound_t *sound = NULL;
    unsigned char wave[44 + 8] = "RIFF\x2C\0\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x80\xBB\0\0\0\x77\1\0\2\0\x10\0data\x08\0\0";

    CHECK(audio->sound_create(mixer, &data, &sound) == PLIB_ERROR_INVALID_ARGUMENT && sound == NULL);
    CHECK(audio->sound_decode(mixer, ".wav", "nonsense", 8, &sound) == PLIB_ERROR_CORRUPT_DATA && sound == NULL);
    CHECK(audio->sound_decode(mixer, ".WAV", wave, sizeof(wave), &sound) == PLIB_OK && sound != NULL);
    CHECK(is_near(audio->sound_get_seconds(sound) * 1000.0f, 4000.0f / (float)RATE));
    CHECK(audio->open_device(mixer) == PLIB_ERROR_WOULD_BLOCK); /* there is none in a test */

    /* Numbers that would break the mix. */
    const plib_audio_voice_t voice = play(mixer, (plib_audio_play_t){ .sound = sound, .volume = NAN, .pitch = INFINITY, .pan = NAN, .is_looping = true, .fade_in_seconds = NAN });

    audio->set_volume(mixer, voice, NAN, NAN);
    audio->set_pitch(mixer, voice, -5.0f);
    audio->set_group_volume(mixer, 1, INFINITY, -3.0f);
    audio->set_group_volume(mixer, 99, 1.0f, 0.0f);
    audio->mix(mixer, output, 1000);

    bool is_sane = true;

    for (int index = 0; index < 2000; ++index)
    {
        is_sane = is_sane && isfinite(output[index]);
    }

    CHECK(is_sane);
    audio->mix(NULL, output, 10);
    audio->stop(NULL, voice, 0.0f);
    audio->destroy(NULL);
    audio->destroy(mixer);
}

int main(void)
{
    audio = plib_audio_get_api();

    test_volume();
    test_fades();
    test_loop();
    test_voices();
    test_pause();
    test_bad_calls();

    CHECK(get_blocks() == 0);
    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
