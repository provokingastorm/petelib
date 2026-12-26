/**
 * @file petelib_replay_api.c
 * @brief Records and plays input (see petelib_replay_api.h).
 *
 * The steps are kept as they go into the file: format, pad count, extra size,
 * seed and step count, then per step the time, the check, 16 bytes per pad and
 * the extra bytes.  Numbers are little-endian.  petelib_save_api.h writes the
 * file and finds damage in it.
 */

#include <math.h>

#include "petelib_internal.h"
#include "petelib_replay_api.h"
#include "petelib_save_api.h"

#define FORMAT 1
#define HEADER_SIZE 24
#define STEP_HEADER_SIZE 8
#define PAD_SIZE 16
#define DEFAULT_MAX_STEPS (60 * 60 * 60)
#define FIRST_CAPACITY 1024 /**< steps */
#define HASH_START 2166136261u
#define HASH_FACTOR 16777619u

struct plib_replay_s
{
    const plib_core_api_t *core;
    char kind[PLIB_SAVE_MAX_KIND];
    uint32_t version;
    int32_t pad_count;
    int32_t extra_size;
    int32_t max_steps;
    int32_t step_count;
    int32_t capacity;
    uint64_t seed;
    size_t step_size;
    unsigned char *bytes; /**< the header, then `capacity` steps */
};

static void put_number(unsigned char *const bytes, const uint64_t value, const int count)
{
    for (int index = 0; index < count; ++index)
    {
        bytes[index] = (unsigned char)(value >> (8 * index));
    }
}

static uint64_t take_number(const unsigned char *const bytes, const int count)
{
    uint64_t value = 0;

    for (int index = 0; index < count; ++index)
    {
        value |= (uint64_t)bytes[index] << (8 * index);
    }

    return value;
}

static void put_float(unsigned char *const bytes, const float value)
{
    uint32_t bits = 0;

    memcpy(&bits, &value, sizeof(bits));
    put_number(bytes, bits, 4);
}

static float take_float(const unsigned char *const bytes)
{
    const uint32_t bits = (uint32_t)take_number(bytes, 4);
    float value = 0.0f;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

/* ========================================================================== */
/* Replays                                                                    */
/* ========================================================================== */

static void destroy(plib_replay_t *const replay)
{
    if (replay != NULL)
    {
        replay->core->release(replay->bytes);
        replay->core->release(replay);
    }
}

static bool is_kind(const char *const kind)
{
    return kind != NULL && kind[0] != '\0' && strlen(kind) < PLIB_SAVE_MAX_KIND;
}

static bool is_shape(const int32_t pad_count, const int32_t extra_size)
{
    return pad_count >= 1 && pad_count <= PLIB_REPLAY_MAX_PADS && extra_size >= 0 && extra_size <= PLIB_REPLAY_MAX_EXTRA;
}

static size_t get_step_size(const int32_t pad_count, const int32_t extra_size)
{
    return STEP_HEADER_SIZE + (size_t)pad_count * PAD_SIZE + (size_t)extra_size;
}

static plib_result_t create(const plib_core_api_t *const core, const plib_replay_config_t *const config, plib_replay_t **const out_replay)
{
    if (out_replay != NULL)
    {
        *out_replay = NULL;
    }

    if (core == NULL || config == NULL || out_replay == NULL || config->struct_size < sizeof(*config))
    {
        return plib_internal_bad_call(core, PLIB_REPLAY_API_NAME, "create: a pointer is NULL or struct_size is not set");
    }

    if (!is_kind(config->kind) || !is_shape(config->pad_count, config->extra_size) || config->max_steps < 0)
    {
        return plib_internal_bad_call(core, PLIB_REPLAY_API_NAME, "create: kind, pad_count, extra_size or max_steps is out of range");
    }

    plib_replay_t *const replay = (plib_replay_t *)plib_internal_allocate(core, PLIB_REPLAY_API_NAME, sizeof(*replay));

    if (replay == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    memcpy(replay->kind, config->kind, strlen(config->kind) + 1);

    replay->core = core;
    replay->version = config->version;
    replay->pad_count = config->pad_count;
    replay->extra_size = config->extra_size;
    replay->max_steps = (config->max_steps > 0) ? config->max_steps : DEFAULT_MAX_STEPS;
    replay->seed = config->seed;
    replay->step_size = get_step_size(config->pad_count, config->extra_size);
    *out_replay = replay;
    return PLIB_OK;
}

static plib_result_t reserve_steps(plib_replay_t *const replay, const int32_t count)
{
    if (count <= replay->capacity)
    {
        return PLIB_OK;
    }

    if ((size_t)count > (PLIB_SAVE_MAX_BYTES - HEADER_SIZE) / replay->step_size)
    {
        return PLIB_ERROR_CAPACITY; /* it could not be saved */
    }

    const size_t most = (PLIB_SAVE_MAX_BYTES - HEADER_SIZE) / replay->step_size;
    const size_t doubled = (replay->capacity > 0) ? (size_t)replay->capacity * 2 : FIRST_CAPACITY;
    const size_t wanted = (doubled > (size_t)count) ? doubled : (size_t)count;
    const size_t capacity = (wanted < most) ? wanted : most;
    unsigned char *const bytes = (unsigned char *)replay->core->allocate(HEADER_SIZE + capacity * replay->step_size, 0, PLIB_REPLAY_API_NAME);

    if (bytes == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    if (replay->bytes != NULL)
    {
        memcpy(bytes, replay->bytes, HEADER_SIZE + (size_t)replay->step_count * replay->step_size);
    }

    replay->core->release(replay->bytes);

    replay->bytes = bytes;
    replay->capacity = (int32_t)capacity;
    return PLIB_OK;
}

static unsigned char *get_step_bytes(const plib_replay_t *const replay, const int32_t index)
{
    return replay->bytes + HEADER_SIZE + (size_t)index * replay->step_size;
}

static plib_result_t add_step(plib_replay_t *const replay, const plib_replay_step_t *const step)
{
    if (replay == NULL || step == NULL || step->struct_size < sizeof(*step) || !isfinite(step->delta_seconds))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (replay->step_count >= replay->max_steps)
    {
        return PLIB_ERROR_CAPACITY;
    }

    const plib_result_t result = reserve_steps(replay, replay->step_count + 1);

    if (result != PLIB_OK)
    {
        return result;
    }

    unsigned char *bytes = get_step_bytes(replay, replay->step_count);

    put_float(bytes, step->delta_seconds);
    put_number(bytes + 4, step->check, 4);

    bytes += STEP_HEADER_SIZE;

    for (int32_t pad = 0; pad < replay->pad_count; ++pad)
    {
        const plib_input_sample_t *const sample = &step->samples[pad];

        put_number(bytes, sample->down, 4);
        put_number(bytes + 4, sample->from_pad, 4);
        put_float(bytes + 8, sample->stick.x);
        put_float(bytes + 12, sample->stick.y);

        bytes += PAD_SIZE;
    }

    if (step->extra != NULL)
    {
        memcpy(bytes, step->extra, (size_t)replay->extra_size);
    }
    else
    {
        memset(bytes, 0, (size_t)replay->extra_size);
    }

    replay->step_count += 1;
    return PLIB_OK;
}

static plib_result_t get_step(const plib_replay_t *const replay, const int32_t index, plib_replay_step_t *const out_step)
{
    if (out_step == NULL || out_step->struct_size < sizeof(*out_step))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    out_step->delta_seconds = 0.0f;
    out_step->check = 0;
    out_step->extra = NULL;

    for (int pad = 0; pad < PLIB_REPLAY_MAX_PADS; ++pad)
    {
        out_step->samples[pad] = (plib_input_sample_t){ .struct_size = sizeof(plib_input_sample_t) };
    }

    if (replay == NULL || index < 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (index >= replay->step_count)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    const unsigned char *bytes = get_step_bytes(replay, index);

    out_step->delta_seconds = take_float(bytes);
    out_step->check = (uint32_t)take_number(bytes + 4, 4);
    bytes += STEP_HEADER_SIZE;

    for (int32_t pad = 0; pad < replay->pad_count; ++pad)
    {
        plib_input_sample_t *const sample = &out_step->samples[pad];

        sample->down = (uint32_t)take_number(bytes, 4);
        sample->from_pad = (uint32_t)take_number(bytes + 4, 4);
        sample->stick = (plib_vec2_t){ take_float(bytes + 8), take_float(bytes + 12) };
        bytes += PAD_SIZE;
    }

    out_step->extra = (replay->extra_size > 0) ? bytes : NULL;
    return PLIB_OK;
}

static plib_result_t get_info(const plib_replay_t *const replay, plib_replay_info_t *const out_info)
{
    if (replay == NULL || out_info == NULL || out_info->struct_size < sizeof(*out_info))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    out_info->version = replay->version;
    out_info->pad_count = replay->pad_count;
    out_info->extra_size = replay->extra_size;
    out_info->seed = replay->seed;
    out_info->step_count = replay->step_count;
    out_info->seconds = 0.0;

    for (int32_t index = 0; index < replay->step_count; ++index)
    {
        out_info->seconds += (double)take_float(get_step_bytes(replay, index));
    }

    return PLIB_OK;
}

/* ========================================================================== */
/* Files                                                                      */
/* ========================================================================== */

static plib_result_t save(const plib_replay_t *const replay, const char *const path)
{
    unsigned char header[HEADER_SIZE];

    if (replay == NULL || path == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    put_number(header, FORMAT, 4);
    put_number(header + 4, (uint64_t)replay->pad_count, 4);
    put_number(header + 8, (uint64_t)replay->extra_size, 4);
    put_number(header + 12, (uint64_t)replay->step_count, 4);
    put_number(header + 16, replay->seed, 8);

    const bool is_empty = replay->bytes == NULL;
    const plib_save_write_t file = {
        .struct_size = sizeof(file),
        .path = path,
        .kind = replay->kind,
        .version = replay->version,
        .data = is_empty ? header : replay->bytes,
        .size = HEADER_SIZE + (size_t)replay->step_count * replay->step_size,
    };

    if (!is_empty)
    {
        memcpy(replay->bytes, header, HEADER_SIZE);
    }

    return plib_save_get_api()->write(replay->core, &file);
}

/** @brief Fills a replay from a file's contents.  The checksum doesn't stop a made-up file. */
static plib_result_t read_contents(const plib_core_api_t *const core, const char *const kind, const plib_save_data_t *const file, plib_replay_t **const out_replay)
{
    const unsigned char *const bytes = (const unsigned char *)file->data;

    if (file->size < HEADER_SIZE)
    {
        return PLIB_ERROR_CORRUPT_DATA;
    }

    if (take_number(bytes, 4) != FORMAT)
    {
        return PLIB_ERROR_UNSUPPORTED;
    }

    const uint64_t pad_count = take_number(bytes + 4, 4);
    const uint64_t extra_size = take_number(bytes + 8, 4);
    const uint64_t step_count = take_number(bytes + 12, 4);

    if (pad_count > PLIB_REPLAY_MAX_PADS || extra_size > PLIB_REPLAY_MAX_EXTRA || !is_shape((int32_t)pad_count, (int32_t)extra_size))
    {
        return PLIB_ERROR_CORRUPT_DATA;
    }

    const size_t step_size = get_step_size((int32_t)pad_count, (int32_t)extra_size);

    if (step_count > INT32_MAX || file->size != HEADER_SIZE + step_count * step_size)
    {
        return PLIB_ERROR_CORRUPT_DATA;
    }

    const plib_replay_config_t config = { .struct_size = sizeof(config), .kind = kind, .version = file->version, .pad_count = (int32_t)pad_count, .extra_size = (int32_t)extra_size, .seed = take_number(bytes + 16, 8) };
    plib_result_t result = create(core, &config, out_replay);

    if (result != PLIB_OK)
    {
        return result;
    }

    result = reserve_steps(*out_replay, (int32_t)step_count);

    if (result != PLIB_OK)
    {
        destroy(*out_replay);

        *out_replay = NULL;
        return result;
    }

    if (step_count > 0)
    {
        memcpy((*out_replay)->bytes, bytes, file->size);

        (*out_replay)->step_count = (int32_t)step_count;
    }

    return PLIB_OK;
}

static plib_result_t load(const plib_core_api_t *const core, const char *const path, const char *const kind, const uint32_t version, plib_replay_t **const out_replay)
{
    const plib_save_api_t *const files = plib_save_get_api();
    plib_save_data_t file = { .struct_size = sizeof(file) };

    if (out_replay != NULL)
    {
        *out_replay = NULL;
    }

    if (core == NULL || path == NULL || !is_kind(kind) || out_replay == NULL)
    {
        return plib_internal_bad_call(core, PLIB_REPLAY_API_NAME, "load: a pointer is NULL or the kind is too long");
    }

    plib_result_t result = files->read(core, path, kind, &file);

    if (result != PLIB_OK)
    {
        return result;
    }

    result = (file.version == version) ? read_contents(core, kind, &file, out_replay) : PLIB_ERROR_VERSION_MISMATCH;
    files->release(core, &file);
    return result;
}

/** @brief FNV-1a. */
static uint32_t hash(const void *const data, const size_t size, const uint32_t start)
{
    const unsigned char *const bytes = (const unsigned char *)data;
    uint32_t value = (start != 0) ? start : HASH_START;

    for (size_t index = 0; bytes != NULL && index < size; ++index)
    {
        value = (value ^ bytes[index]) * HASH_FACTOR;
    }

    return value;
}

static const plib_replay_api_t replay_api = {
    .struct_size = sizeof(plib_replay_api_t),
    .create = create,
    .destroy = destroy,
    .add_step = add_step,
    .get_step = get_step,
    .get_info = get_info,
    .save = save,
    .load = load,
    .hash = hash,
};

static const plib_plugin_requirement_v2_t requirements[] = {
    { PLIB_SAVE_API_NAME, PLIB_SAVE_API_MAJOR, 0 },
};

PLIB_INTERNAL_DEFINE_PLUGIN(replay, REPLAY, replay_api, requirements, sizeof(requirements) / sizeof(requirements[0]))
