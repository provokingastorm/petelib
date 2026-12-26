/**
 * @file petelib_jobs_api.c
 * @brief The job system (see petelib_jobs_api.h).
 *
 * One mutex guards the queue and the slots.  One condition wakes everybody who
 * waits, for work or for a job to finish.
 */

#include "petelib_internal.h"
#include "petelib_jobs_api.h"
#include "petelib_os.h"

#define DEFAULT_CAPACITY 1024
#define MAX_CAPACITY 65536
#define MAX_OWNER 32

typedef enum slot_state_e
{
    SLOT_FREE = 0,
    SLOT_QUEUED,
    SLOT_RUNNING
} slot_state_t;

typedef struct slot_s
{
    plib_job_fn run;
    void *user;
    uint32_t generation; /**< counts the jobs this slot had; never 0 */
    int32_t next;        /**< in the queue or the free list; -1 at the end */
    slot_state_t state;
    char owner[MAX_OWNER];
} slot_t;

struct plib_jobs_s
{
    const plib_core_api_t *core;
    plib_os_mutex_t mutex;
    plib_os_condition_t changed;
    slot_t *slots;
    int32_t first_free;
    int32_t first_queued;
    int32_t last_queued;
    int32_t worker_count;
    int32_t capacity;
    bool is_stopping;
    plib_os_thread_t workers[PLIB_JOBS_MAX_WORKERS];
};

/** @brief Runs the oldest queued job.  Call with the mutex held; it is let go while the job runs. */
static bool run_one(plib_jobs_t *const pool)
{
    const int32_t index = pool->first_queued;

    if (index < 0)
    {
        return false;
    }

    slot_t *const slot = &pool->slots[index];
    const plib_job_fn run = slot->run;
    void *const user = slot->user;

    pool->first_queued = slot->next;
    pool->last_queued = (slot->next < 0) ? -1 : pool->last_queued;
    slot->state = SLOT_RUNNING;

    plib_os_mutex_unlock(&pool->mutex);
    run(user);
    plib_os_mutex_lock(&pool->mutex);

    slot->state = SLOT_FREE;
    slot->generation = (slot->generation == UINT32_MAX) ? 1 : slot->generation + 1;
    slot->next = pool->first_free;
    pool->first_free = index;

    plib_os_condition_wake_all(&pool->changed);
    return true;
}

static void run_worker(void *const user)
{
    plib_jobs_t *const pool = (plib_jobs_t *)user;

    plib_os_mutex_lock(&pool->mutex);

    for (;;)
    {
        if (run_one(pool))
        {
            continue;
        }

        if (pool->is_stopping)
        {
            break;
        }

        plib_os_condition_wait(&pool->changed, &pool->mutex);
    }

    plib_os_mutex_unlock(&pool->mutex);
}

static void destroy(plib_jobs_t *const pool)
{
    if (pool == NULL)
    {
        return;
    }

    plib_os_mutex_lock(&pool->mutex);
    pool->is_stopping = true;
    plib_os_condition_wake_all(&pool->changed);
    plib_os_mutex_unlock(&pool->mutex);

    for (int32_t index = 0; index < pool->worker_count; ++index)
    {
        plib_os_thread_join(&pool->workers[index]);
    }

    plib_os_condition_destroy(&pool->changed);
    plib_os_mutex_destroy(&pool->mutex);
    pool->core->release(pool->slots);
    pool->core->release(pool);
}

static plib_result_t create(const plib_core_api_t *const core, const plib_jobs_config_t *const given_config, plib_jobs_t **const out_pool)
{
    static const plib_jobs_config_t defaults = { .struct_size = sizeof(defaults) };
    const plib_jobs_config_t *const config = (given_config != NULL) ? given_config : &defaults;

    if (out_pool != NULL)
    {
        *out_pool = NULL;
    }

    if (core == NULL || out_pool == NULL || config->struct_size < sizeof(*config) || config->worker_count < PLIB_JOBS_NO_WORKERS || config->worker_count > PLIB_JOBS_MAX_WORKERS || config->capacity < 0 || config->capacity > MAX_CAPACITY)
    {
        return plib_internal_bad_call(core, PLIB_JOBS_API_NAME, "create: a pointer is NULL, or a setting is out of range");
    }

    const int32_t capacity = (config->capacity > 0) ? config->capacity : DEFAULT_CAPACITY;
    plib_jobs_t *const pool = (plib_jobs_t *)plib_internal_allocate(core, PLIB_JOBS_API_NAME, sizeof(*pool));
    slot_t *const slots = (slot_t *)plib_internal_allocate(core, PLIB_JOBS_API_NAME, (size_t)capacity * sizeof(*slots));

    if (pool == NULL || slots == NULL)
    {
        core->release(slots);
        core->release(pool);
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    for (int32_t index = 0; index < capacity; ++index)
    {
        slots[index].generation = 1;
        slots[index].next = (index + 1 < capacity) ? index + 1 : -1;
    }

    pool->core = core;
    pool->slots = slots;
    pool->capacity = capacity;
    pool->first_queued = -1;
    pool->last_queued = -1;

    plib_os_mutex_init(&pool->mutex);
    plib_os_condition_init(&pool->changed);

    int32_t wanted = (config->worker_count == PLIB_JOBS_NO_WORKERS) ? 0 : config->worker_count;

    if (config->worker_count == 0)
    {
        wanted = plib_os_get_processor_count() - 1;
        wanted = (wanted < 1) ? 1 : wanted;
        wanted = (wanted > PLIB_JOBS_MAX_WORKERS) ? PLIB_JOBS_MAX_WORKERS : wanted;
    }

    while (pool->worker_count < wanted && plib_os_thread_start(&pool->workers[pool->worker_count], run_worker, pool))
    {
        pool->worker_count += 1;
    }

    if (pool->worker_count < wanted)
    {
        core->log(PLIB_LOG_WARNING, PLIB_JOBS_API_NAME, "not every thread could be started");
    }

    *out_pool = pool;
    return PLIB_OK;
}

static plib_result_t submit(plib_jobs_t *const pool, const char *const owner, const plib_job_fn run, void *const user, plib_job_t *const out_job)
{
    if (out_job != NULL)
    {
        *out_job = PLIB_JOBS_NONE;
    }

    if (pool == NULL || run == NULL || owner == NULL || strlen(owner) >= MAX_OWNER)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (pool->worker_count == 0)
    {
        run(user);
        return PLIB_OK;
    }

    plib_os_mutex_lock(&pool->mutex);

    const int32_t index = pool->first_free;

    if (index >= 0)
    {
        slot_t *const slot = &pool->slots[index];

        pool->first_free = slot->next;
        slot->run = run;
        slot->user = user;
        slot->state = SLOT_QUEUED;
        slot->next = -1;
        memcpy(slot->owner, owner, strlen(owner) + 1);

        if (pool->last_queued >= 0)
        {
            pool->slots[pool->last_queued].next = index;
        }
        else
        {
            pool->first_queued = index;
        }

        pool->last_queued = index;

        if (out_job != NULL)
        {
            *out_job = ((plib_job_t)slot->generation << 32) | (plib_job_t)index;
        }

        plib_os_condition_wake_all(&pool->changed);
    }

    plib_os_mutex_unlock(&pool->mutex);
    return (index >= 0) ? PLIB_OK : PLIB_ERROR_CAPACITY;
}

/** @brief Call with the mutex held. */
static bool is_finished(const plib_jobs_t *const pool, const plib_job_t job)
{
    return job == PLIB_JOBS_NONE || (uint32_t)job >= (uint32_t)pool->capacity || pool->slots[(uint32_t)job].generation != (uint32_t)(job >> 32);
}

static bool is_done(plib_jobs_t *const pool, const plib_job_t job)
{
    if (pool == NULL)
    {
        return true;
    }

    plib_os_mutex_lock(&pool->mutex);

    const bool is_over = is_finished(pool, job);

    plib_os_mutex_unlock(&pool->mutex);
    return is_over;
}

static void wait_for_job(plib_jobs_t *const pool, const plib_job_t job)
{
    if (pool == NULL)
    {
        return;
    }

    plib_os_mutex_lock(&pool->mutex);

    while (!is_finished(pool, job))
    {
        /* Helping keeps jobs that wait for jobs from blocking every thread. */
        if (!run_one(pool))
        {
            plib_os_condition_wait(&pool->changed, &pool->mutex);
        }
    }

    plib_os_mutex_unlock(&pool->mutex);
}

/** @brief The first unfinished job of an owner, or #PLIB_JOBS_NONE.  Call with the mutex held. */
static plib_job_t find_owned(const plib_jobs_t *const pool, const char *const owner)
{
    for (int32_t index = 0; index < pool->capacity; ++index)
    {
        const slot_t *const slot = &pool->slots[index];

        if (slot->state != SLOT_FREE && strcmp(slot->owner, owner) == 0)
        {
            return ((plib_job_t)slot->generation << 32) | (plib_job_t)index;
        }
    }

    return PLIB_JOBS_NONE;
}

static void wait_for_owner(plib_jobs_t *const pool, const char *const owner)
{
    plib_job_t job = PLIB_JOBS_NONE;

    if (pool == NULL || owner == NULL)
    {
        return;
    }

    do
    {
        plib_os_mutex_lock(&pool->mutex);

        job = find_owned(pool, owner);

        plib_os_mutex_unlock(&pool->mutex);
        wait_for_job(pool, job);
    } while (job != PLIB_JOBS_NONE);
}

/** @brief A run_parallel call, on its caller's stack. */
typedef struct split_s
{
    plib_jobs_t *pool;
    plib_job_range_fn run;
    void *user;
    int32_t item_count;
    int32_t batch_size;
    int32_t next;
} split_t;

static void run_batches(void *const user)
{
    split_t *const split = (split_t *)user;

    for (;;)
    {
        plib_os_mutex_lock(&split->pool->mutex);

        const int32_t first = split->next;
        const int32_t left = split->item_count - first;
        const int32_t count = (left < split->batch_size) ? left : split->batch_size;

        split->next += count;

        plib_os_mutex_unlock(&split->pool->mutex);

        if (count <= 0)
        {
            return;
        }

        split->run(split->user, first, count);
    }
}

static plib_result_t run_parallel(plib_jobs_t *const pool, const int32_t item_count, const int32_t batch_size, const plib_job_range_fn run, void *const user)
{
    plib_job_t helpers[PLIB_JOBS_MAX_WORKERS];
    int32_t helper_count = 0;

    if (pool == NULL || run == NULL || item_count < 0 || batch_size <= 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    split_t split = { pool, run, user, item_count, batch_size, 0 };
    const int32_t batch_count = item_count / batch_size + (item_count % batch_size != 0);

    /* This thread takes one batch; no helpers for work it does alone.  A full queue means fewer. */
    while (helper_count < pool->worker_count && helper_count < batch_count - 1 && submit(pool, PLIB_JOBS_API_NAME, run_batches, &split, &helpers[helper_count]) == PLIB_OK)
    {
        helper_count += 1;
    }

    run_batches(&split);

    for (int32_t index = 0; index < helper_count; ++index)
    {
        wait_for_job(pool, helpers[index]);
    }

    return PLIB_OK;
}

static int32_t get_worker_count(const plib_jobs_t *const pool)
{
    return (pool != NULL) ? pool->worker_count : 0;
}

static const plib_jobs_api_t jobs_api = {
    .struct_size = sizeof(plib_jobs_api_t),
    .create = create,
    .destroy = destroy,
    .submit = submit,
    .is_done = is_done,
    .wait = wait_for_job,
    .wait_for_owner = wait_for_owner,
    .run_parallel = run_parallel,
    .get_worker_count = get_worker_count,
};

PLIB_INTERNAL_DEFINE_PLUGIN(jobs, JOBS, jobs_api, NULL, 0)
