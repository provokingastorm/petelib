/**
 * @file petelib_jobs_api.h
 * @brief Work on other threads, as a function table.
 *
 * A pool has worker threads that take jobs from a queue, oldest first.
 *
 * @code{.c}
 * jobs->submit(pool, "my_game", build_map, &map, &job);
 * ...
 * if (jobs->is_done(pool, job)) { use(&map); }
 * @endcode
 *
 * Any thread may call these functions, jobs included, except `create` and
 * `destroy`.  raylib's drawing and window functions work on the main thread
 * only, so not in a job.
 *
 * @par Reloading
 * Jobs run your plugin's code.  Call wait_for_owner in `suspend` and `stop`,
 * or a job goes on in code that is no longer there.
 */

#ifndef PETELIB_JOBS_API_H
#define PETELIB_JOBS_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_JOBS_API_NAME "plib.jobs"
#define PLIB_JOBS_API_MAJOR 1
#define PLIB_JOBS_API_MINOR 0

#define PLIB_JOBS_NO_WORKERS (-1) /**< every job runs inside `submit` */
#define PLIB_JOBS_MAX_WORKERS 32
#define PLIB_JOBS_NONE 0 /**< not a job; counts as done */

    typedef struct plib_jobs_s plib_jobs_t;
    typedef uint64_t plib_job_t;

    typedef void (*plib_job_fn)(void *user);
    /** @brief Does the items `first` to `first + count - 1`. */
    typedef void (*plib_job_range_fn)(void *user, int32_t first, int32_t count);

    typedef struct plib_jobs_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_jobs_config_t) */
        /** @brief Threads to start.  0: one fewer than the computer has processors, but at
         * least 1.  #PLIB_JOBS_NO_WORKERS for tests and systems without threads. */
        int32_t worker_count;
        int32_t capacity; /**< most unfinished jobs; 0 for 1024 */
    } plib_jobs_config_t;

    typedef struct plib_jobs_api_s
    {
        uint32_t struct_size;
        /** @brief `config` may be NULL for the defaults. */
        plib_result_t (*create)(const plib_core_api_t *core, const plib_jobs_config_t *config, plib_jobs_t **out_pool);
        /** @brief Finishes every job, then stops the threads. */
        void (*destroy)(plib_jobs_t *pool);
        /**
         * @brief Queues a job.  `out_job` may be NULL.
         * @return PLIB_ERROR_CAPACITY when too many are unfinished.
         */
        plib_result_t (*submit)(plib_jobs_t *pool, const char *owner, plib_job_fn run, void *user, plib_job_t *out_job);
        bool (*is_done)(plib_jobs_t *pool, plib_job_t job);
        /** @brief Returns when the job is done.  Runs other queued jobs meanwhile. */
        void (*wait)(plib_jobs_t *pool, plib_job_t job);
        /** @brief Returns when every job of the owner is done.  Not from one of those jobs. */
        void (*wait_for_owner)(plib_jobs_t *pool, const char *owner);
        /**
         * @brief Splits `item_count` items over the threads, this one included, and returns when
         * all are done.
         *
         * `batch_size` items go to one call; make a batch worth at least some microseconds.
         */
        plib_result_t (*run_parallel)(plib_jobs_t *pool, int32_t item_count, int32_t batch_size, plib_job_range_fn run, void *user);
        int32_t (*get_worker_count)(const plib_jobs_t *pool);
    } plib_jobs_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_jobs_api_t *plib_jobs_get_api(void);

    /** @brief The job system as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_jobs_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_JOBS_API_H */
