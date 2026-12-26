/**
 * @file test_synth.c
 * @brief Checks that noise can come from a stream of the caller's own.
 */

#include <stdio.h>
#include <string.h>

#include "check.h"
#include "petelib.h"

#define SAMPLE_COUNT 2000
#define SAMPLE_RATE 8000

static int checks_run = 0;
static int checks_failed = 0;

int main(void)
{
    static float shared[SAMPLE_COUNT];
    static float own[SAMPLE_COUNT];
    const plib_synth_voice_t voice = {
        .oscillator = PLIB_SYNTH_OSCILLATOR_NOISE,
        .frequency_start = 440.0f,
        .frequency_end = 440.0f,
        .duration = 0.2f,
        .volume = 1.0f,
    };
    unsigned int noise = 1234u;
    bool is_same = true;

    /* The same seed gives the same noise as the shared stream. */
    plib_synth_set_noise_seed(1234u);

    for (int index = 0; index < 100; ++index)
    {
        is_same = is_same && plib_synth_noise_sample() == plib_synth_noise_sample_from(&noise);
    }

    CHECK(is_same);

    plib_synth_set_noise_seed(77u);
    noise = 77u;
    plib_synth_render_voice(shared, SAMPLE_COUNT, 0, &voice, SAMPLE_RATE, false);
    plib_synth_render_voice_from(own, SAMPLE_COUNT, 0, &voice, SAMPLE_RATE, false, &noise);
    CHECK(memcmp(shared, own, sizeof(own)) == 0);

    float loudest = 0.0f;

    for (int index = 0; index < SAMPLE_COUNT; ++index)
    {
        loudest = (own[index] > loudest) ? own[index] : loudest;
    }

    CHECK(loudest > 0.0f);

    /* Using one stream leaves the other alone. */
    plib_synth_set_noise_seed(5u);

    const float first = plib_synth_noise_sample();

    plib_synth_set_noise_seed(5u);
    plib_synth_render_voice_from(own, SAMPLE_COUNT, 0, &voice, SAMPLE_RATE, false, &noise);
    CHECK(plib_synth_noise_sample() == first);

    /* A zeroed state block is a valid seed. */
    noise = 0u;
    CHECK(plib_synth_noise_sample_from(&noise) != plib_synth_noise_sample_from(&noise));
    CHECK(noise != 0u);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
