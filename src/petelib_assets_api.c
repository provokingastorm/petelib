/**
 * @file petelib_assets_api.c
 * @brief Background loading (see petelib_assets_api.h).
 *
 * While an asset's job runs, only the job touches its `loaded` part.  The job
 * system's lock orders the two threads: the main thread reads it only after
 * `is_done`.
 */

#include <stdio.h>

#include "petelib_assets_api.h"
#include "petelib_internal.h"
#include "petelib_os.h"

#define MAX_FILE_SIZE ((size_t)1024 * 1024 * 1024)
#define MESSAGE_SIZE 256
#define WATCH_SECONDS 0.25 /**< between two looks at the same file */

/** @brief What a job makes, or what the game uses. */
typedef struct content_s
{
    void *file;
    size_t size;
    plib_aseprite_document_t *document;
    plib_sprite_t *sprite;
    plib_audio_sound_t *sound;
} content_t;

typedef struct asset_s
{
    plib_assets_t *assets;
    char *path; /**< with the folder; NULL when the entry is free */
    plib_asset_kind_t kind;
    plib_asset_state_t state;
    plib_result_t result;
    uint32_t generation;
    uint32_t version;
    int32_t reference_count;
    content_t current;

    bool is_wanted;  /**< a job should start as soon as there is room */
    bool is_running; /**< a job has it */
    plib_job_t job;
    content_t loaded;
    plib_result_t loaded_result;
    plib_os_stamp_t loaded_stamp; /**< the file's, from before it was read */

    plib_os_stamp_t seen_stamp; /**< at the last look */
    double next_look;
} asset_t;

struct plib_assets_s
{
    const plib_core_api_t *core;
    const plib_jobs_api_t *jobs;
    const plib_aseprite_api_t *aseprite;
    const plib_sprite_api_t *sprites;
    const plib_audio_api_t *audio;
    plib_jobs_t *pool;
    plib_audio_t *mixer;
    bool is_watching;
    char folder[PLIB_OS_MAX_PATH];
    asset_t entries[PLIB_ASSETS_MAX];
};

static void free_content(const plib_assets_t *const assets, content_t *const content)
{
    assets->core->release(content->file);
    assets->aseprite->destroy(content->document);
    assets->sprites->sprite_destroy(content->sprite);
    assets->audio->sound_destroy(assets->mixer, content->sound);
    memset(content, 0, sizeof(*content));
}

/** @brief The job: reads and decodes one file. */
static void load_asset(void *const user)
{
    asset_t *const asset = (asset_t *)user;
    const plib_assets_t *const assets = asset->assets;
    content_t *const loaded = &asset->loaded;
    void *file = NULL;
    size_t size = 0;

    asset->loaded_stamp = plib_os_get_stamp(asset->path);
    asset->loaded_result = plib_os_read_file(assets->core, PLIB_ASSETS_API_NAME, asset->path, MAX_FILE_SIZE, &file, &size);

    if (asset->loaded_result != PLIB_OK)
    {
        return;
    }

    if (asset->kind == PLIB_ASSET_FILE)
    {
        loaded->file = file;
        loaded->size = size;
        return;
    }

    if (asset->kind == PLIB_ASSET_SOUND)
    {
        const char *const extension = strrchr(asset->path, '.');

        asset->loaded_result = assets->audio->sound_decode(assets->mixer, (extension != NULL) ? extension : "", file, size, &loaded->sound);
    }
    else
    {
        asset->loaded_result = assets->aseprite->load_memory(assets->core, file, size, &loaded->document);
    }

    assets->core->release(file);
}

static void start_job(asset_t *const asset)
{
    const plib_assets_t *const assets = asset->assets;

    /* First, because without workers the job runs right here. */
    asset->is_wanted = false;
    asset->is_running = true;

    if (assets->jobs->submit(assets->pool, PLIB_ASSETS_API_NAME, load_asset, asset, &asset->job) != PLIB_OK)
    {
        /* The queue is full: `update` tries again. */
        asset->is_wanted = true;
        asset->is_running = false;
    }
}

static void free_entry(asset_t *const asset)
{
    const plib_assets_t *const assets = asset->assets;
    const uint32_t generation = asset->generation;

    free_content(assets, &asset->current);
    free_content(assets, &asset->loaded);
    assets->core->release(asset->path);
    memset(asset, 0, sizeof(*asset));

    asset->generation = (generation >= 0xFFFFu) ? 1 : generation + 1;
}

/** @brief Takes over what the job made.  The job must be done. */
static void finish_job(asset_t *const asset)
{
    const plib_assets_t *const assets = asset->assets;

    asset->is_running = false;

    if (asset->reference_count == 0)
    {
        free_entry(asset);
        return;
    }

    if (asset->loaded_result == PLIB_OK && asset->kind == PLIB_ASSET_SPRITE)
    {
        plib_aseprite_document_t *const document = asset->loaded.document;

        asset->loaded.document = NULL; /* the sprite has it now, or it is gone */
        asset->loaded_result = assets->sprites->sprite_create(assets->core, document, &asset->loaded.sprite);
    }

    if (asset->loaded_result == PLIB_ERROR_PLATFORM)
    {
        asset->loaded_stamp.write_time = PLIB_OS_NO_TIME; /* maybe locked while it is being saved: look again */
    }

    asset->seen_stamp = asset->loaded_stamp;

    if (asset->loaded_result == PLIB_OK)
    {
        free_content(assets, &asset->current);

        asset->current = asset->loaded;
        asset->state = PLIB_ASSET_READY;
        asset->result = PLIB_OK;
        asset->version += 1;
        memset(&asset->loaded, 0, sizeof(asset->loaded));
        return;
    }

    char message[MESSAGE_SIZE];

    snprintf(message, sizeof(message), "%.180s: %s", asset->path, plib_result_get_text(asset->loaded_result));
    assets->core->log(PLIB_LOG_ERROR, PLIB_ASSETS_API_NAME, message);

    if (asset->state != PLIB_ASSET_READY)
    {
        asset->state = PLIB_ASSET_FAILED;
        asset->result = asset->loaded_result;
    }
}

/** @brief Has the file changed, and stopped changing? */
static bool is_file_changed(asset_t *const asset, const double now)
{
    if (now < asset->next_look)
    {
        return false;
    }

    const plib_os_stamp_t stamp = plib_os_get_stamp(asset->path);
    const bool is_settled = plib_os_is_same_stamp(stamp, asset->seen_stamp);

    asset->next_look = now + WATCH_SECONDS;
    asset->seen_stamp = stamp;
    return is_settled && stamp.write_time != PLIB_OS_NO_TIME && !plib_os_is_same_stamp(stamp, asset->loaded_stamp);
}

/* ========================================================================== */
/* The table                                                                  */
/* ========================================================================== */

static plib_result_t create(const plib_core_api_t *const core, const plib_assets_config_t *const config, plib_assets_t **const out_assets)
{
    if (out_assets != NULL)
    {
        *out_assets = NULL;
    }

    if (core == NULL || out_assets == NULL || config == NULL || config->struct_size < sizeof(*config) || config->pool == NULL || (config->folder != NULL && strlen(config->folder) + 2 > PLIB_OS_MAX_PATH))
    {
        return plib_internal_bad_call(core, PLIB_ASSETS_API_NAME, "create: a pointer is NULL, or the folder is too long");
    }

    plib_assets_t *const assets = (plib_assets_t *)plib_internal_allocate(core, PLIB_ASSETS_API_NAME, sizeof(*assets));

    if (assets == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    assets->core = core;
    assets->jobs = plib_jobs_get_api();
    assets->aseprite = plib_aseprite_get_api();
    assets->sprites = plib_sprite_get_api();
    assets->audio = plib_audio_get_api();
    assets->pool = config->pool;
    assets->mixer = config->mixer;
    assets->is_watching = config->is_watching;

    if (config->folder != NULL && config->folder[0] != '\0')
    {
        const size_t length = strlen(config->folder);
        const char last = config->folder[length - 1];

        snprintf(assets->folder, sizeof(assets->folder), "%s%s", config->folder, (last == '/' || last == '\\') ? "" : "/");
    }

    for (int32_t index = 0; index < PLIB_ASSETS_MAX; ++index)
    {
        assets->entries[index].generation = 1;
    }

    *out_assets = assets;
    return PLIB_OK;
}

static void destroy(plib_assets_t *const assets)
{
    if (assets == NULL)
    {
        return;
    }

    for (int32_t index = 0; index < PLIB_ASSETS_MAX; ++index)
    {
        asset_t *const asset = &assets->entries[index];

        if (asset->path != NULL)
        {
            assets->jobs->wait(assets->pool, asset->is_running ? asset->job : PLIB_JOBS_NONE);
            free_entry(asset);
        }
    }

    assets->core->release(assets);
}

static asset_t *find_asset(const plib_assets_t *const assets, const plib_asset_t id)
{
    const uint32_t index = id & 0xFFFFu;

    if (assets == NULL || index >= PLIB_ASSETS_MAX)
    {
        return NULL;
    }

    const asset_t *const asset = &assets->entries[index];

    return (asset->path != NULL && asset->reference_count > 0 && asset->generation == id >> 16) ? (asset_t *)asset : NULL;
}

static plib_asset_t get_id(const plib_assets_t *const assets, const asset_t *const asset)
{
    return (asset->generation << 16) | (uint32_t)(asset - assets->entries);
}

static plib_result_t request(plib_assets_t *const assets, const plib_asset_kind_t kind, const char *const path, plib_asset_t *const out_asset)
{
    asset_t *free_place = NULL;

    if (out_asset != NULL)
    {
        *out_asset = PLIB_ASSETS_NONE;
    }

    if (assets == NULL || path == NULL || path[0] == '\0' || out_asset == NULL || kind < PLIB_ASSET_FILE || kind > PLIB_ASSET_SOUND || (kind == PLIB_ASSET_SOUND && assets->mixer == NULL))
    {
        return plib_internal_bad_call((assets != NULL) ? assets->core : NULL, PLIB_ASSETS_API_NAME, "request: a pointer is NULL, or a sound without a mixer");
    }

    const size_t folder_length = strlen(assets->folder);

    for (int32_t index = 0; index < PLIB_ASSETS_MAX; ++index)
    {
        asset_t *const asset = &assets->entries[index];

        if (asset->path == NULL)
        {
            free_place = (free_place == NULL) ? asset : free_place;
        }
        else if (asset->kind == kind && strcmp(asset->path + folder_length, path) == 0)
        {
            /* Also one that was released while its job is still running. */
            asset->reference_count += 1;
            *out_asset = get_id(assets, asset);
            return PLIB_OK;
        }
    }

    if (free_place == NULL)
    {
        return PLIB_ERROR_CAPACITY;
    }

    const size_t capacity = folder_length + strlen(path) + 1;

    if (capacity > PLIB_OS_MAX_PATH)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    char *const full_path = (char *)plib_internal_allocate(assets->core, PLIB_ASSETS_API_NAME, capacity);

    if (full_path == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    snprintf(full_path, capacity, "%s%s", assets->folder, path);

    free_place->assets = assets;
    free_place->path = full_path;
    free_place->kind = kind;
    free_place->reference_count = 1;
    start_job(free_place);

    *out_asset = get_id(assets, free_place);
    return PLIB_OK;
}

static void release(plib_assets_t *const assets, const plib_asset_t id)
{
    asset_t *const asset = find_asset(assets, id);

    if (asset == NULL)
    {
        return;
    }

    asset->reference_count -= 1;

    /* With a job running, `update` frees it later. */
    if (asset->reference_count == 0 && !asset->is_running)
    {
        free_entry(asset);
    }
}

static void update(plib_assets_t *const assets, const float budget_seconds)
{
    if (assets == NULL)
    {
        return;
    }

    const double start = assets->core->time_seconds();
    bool has_time = true;

    for (int32_t index = 0; index < PLIB_ASSETS_MAX; ++index)
    {
        asset_t *const asset = &assets->entries[index];

        if (asset->path == NULL)
        {
            continue;
        }

        if (asset->is_running)
        {
            if (has_time && assets->jobs->is_done(assets->pool, asset->job))
            {
                finish_job(asset);

                has_time = assets->core->time_seconds() - start < (double)budget_seconds;
            }
        }
        else if (asset->is_wanted || (assets->is_watching && is_file_changed(asset, start)))
        {
            start_job(asset);
        }
    }
}

static plib_asset_state_t get_state(const plib_assets_t *const assets, const plib_asset_t id)
{
    const asset_t *const asset = find_asset(assets, id);

    return (asset != NULL) ? asset->state : PLIB_ASSET_FAILED;
}

static plib_asset_state_t wait_for_asset(plib_assets_t *const assets, const plib_asset_t id)
{
    asset_t *const asset = find_asset(assets, id);

    while (asset != NULL && asset->state == PLIB_ASSET_LOADING)
    {
        if (asset->is_running)
        {
            assets->jobs->wait(assets->pool, asset->job);
            finish_job(asset);
        }
        else
        {
            /* The queue was full.  Finishing what is in it makes room. */
            assets->jobs->wait_for_owner(assets->pool, PLIB_ASSETS_API_NAME);
            start_job(asset);
        }
    }

    return get_state(assets, id);
}

static plib_result_t get_result(const plib_assets_t *const assets, const plib_asset_t id)
{
    const asset_t *const asset = find_asset(assets, id);

    if (asset == NULL)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    return (asset->state == PLIB_ASSET_LOADING) ? PLIB_ERROR_WOULD_BLOCK : asset->result;
}

static plib_result_t get_progress(const plib_assets_t *const assets, plib_assets_progress_t *const out_progress)
{
    if (assets == NULL || out_progress == NULL || out_progress->struct_size < sizeof(*out_progress))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    out_progress->total = 0;
    out_progress->finished = 0;
    out_progress->failed = 0;

    for (int32_t index = 0; index < PLIB_ASSETS_MAX; ++index)
    {
        const asset_t *const asset = &assets->entries[index];

        if (asset->path != NULL && asset->reference_count > 0)
        {
            out_progress->total += 1;
            out_progress->finished += asset->state != PLIB_ASSET_LOADING;
            out_progress->failed += asset->state == PLIB_ASSET_FAILED;
        }
    }

    return PLIB_OK;
}

static uint32_t get_version(const plib_assets_t *const assets, const plib_asset_t id)
{
    const asset_t *const asset = find_asset(assets, id);

    return (asset != NULL) ? asset->version : 0;
}

static const void *get_file(const plib_assets_t *const assets, const plib_asset_t id, size_t *const out_size)
{
    const asset_t *const asset = find_asset(assets, id);

    if (out_size != NULL)
    {
        *out_size = (asset != NULL) ? asset->current.size : 0;
    }

    return (asset != NULL) ? asset->current.file : NULL;
}

static const plib_sprite_t *get_sprite(const plib_assets_t *const assets, const plib_asset_t id)
{
    const asset_t *const asset = find_asset(assets, id);

    return (asset != NULL) ? asset->current.sprite : NULL;
}

static const plib_aseprite_document_t *get_document(const plib_assets_t *const assets, const plib_asset_t id)
{
    const asset_t *const asset = find_asset(assets, id);

    if (asset == NULL)
    {
        return NULL;
    }

    return (asset->current.sprite != NULL) ? assets->sprites->get_document(asset->current.sprite) : asset->current.document;
}

static const plib_audio_sound_t *get_sound(const plib_assets_t *const assets, const plib_asset_t id)
{
    const asset_t *const asset = find_asset(assets, id);

    return (asset != NULL) ? asset->current.sound : NULL;
}

static const plib_assets_api_t assets_api = {
    .struct_size = sizeof(plib_assets_api_t),
    .create = create,
    .destroy = destroy,
    .request = request,
    .release = release,
    .update = update,
    .wait = wait_for_asset,
    .get_state = get_state,
    .get_result = get_result,
    .get_progress = get_progress,
    .get_version = get_version,
    .get_file = get_file,
    .get_document = get_document,
    .get_sprite = get_sprite,
    .get_sound = get_sound,
};

static const plib_plugin_requirement_v2_t requirements[] = {
    { PLIB_JOBS_API_NAME, PLIB_JOBS_API_MAJOR, 0 },
    { PLIB_ASEPRITE_API_NAME, PLIB_ASEPRITE_API_MAJOR, 0 },
    { PLIB_SPRITE_API_NAME, PLIB_SPRITE_API_MAJOR, 0 },
    { PLIB_AUDIO_API_NAME, PLIB_AUDIO_API_MAJOR, 0 },
};

PLIB_INTERNAL_DEFINE_PLUGIN(assets, ASSETS, assets_api, requirements, sizeof(requirements) / sizeof(requirements[0]))
