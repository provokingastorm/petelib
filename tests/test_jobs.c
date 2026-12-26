/**
 * @file test_jobs.c
 * @brief Runs jobs on real threads: results, order, waiting, full queues and shutdown.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "petelib_jobs_api.h"
#include "petelib_os.h"

#include "check.h"

static int checks_run = 0;
static int checks_failed = 0;

static size_t get_blocks(void)
{
    plib_core_memory_stats_t stats;

    plib_core_get_memory_stats(&stats, NULL);
    return stats.blocks;
}

#define ITEMS 100000

static const plib_jobs_api_t *jobs = NULL;
static const plib_core_api_t *core = NULL;

/** @brief Something many jobs change at once. */
typedef struct counter_s
{
    plib_os_mutex_t mutex;
    plib_os_condition_t opened;
    plib_jobs_t *pool;
    int value;
    int order[8];
    bool is_open;
} counter_t;

static void add_one(void *const user)
{
    counter_t *const counter = (counter_t *)user;

    plib_os_mutex_lock(&counter->mutex);
    counter->value += 1;
    plib_os_mutex_unlock(&counter->mutex);
}

/** @brief Holds a worker until the test opens the gate. */
static void wait_at_gate(void *const user)
{
    counter_t *const counter = (counter_t *)user;

    plib_os_mutex_lock(&counter->mutex);

    while (!counter->is_open)
    {
        plib_os_condition_wait(&counter->opened, &counter->mutex);
    }

    plib_os_mutex_unlock(&counter->mutex);
}

static void open_gate(counter_t *const counter)
{
    plib_os_mutex_lock(&counter->mutex);
    counter->is_open = true;
    plib_os_condition_wake_all(&counter->opened);
    plib_os_mutex_unlock(&counter->mutex);
}

static plib_jobs_t *create_pool(counter_t *const counter, const int32_t worker_count, const int32_t capacity)
{
    const plib_jobs_config_t config = { .struct_size = sizeof(config), .worker_count = worker_count, .capacity = capacity };
    plib_jobs_t *pool = NULL;

    memset(counter, 0, sizeof(*counter));
    plib_os_mutex_init(&counter->mutex);
    plib_os_condition_init(&counter->opened);
    CHECK(jobs->create(core, &config, &pool) == PLIB_OK);

    counter->pool = pool;
    return pool;
}

static void test_many(void)
{
    counter_t counter;
    plib_jobs_t *const pool = create_pool(&counter, 4, 0);
    plib_job_t last = PLIB_JOBS_NONE;
    plib_job_t first = PLIB_JOBS_NONE;

    CHECK(jobs->get_worker_count(pool) == 4);
    CHECK(jobs->submit(pool, "a", add_one, &counter, &first) == PLIB_OK && first != PLIB_JOBS_NONE);
    jobs->wait(pool, first);
    CHECK(counter.value == 1 && jobs->is_done(pool, first));

    for (int index = 0; index < 20000; ++index)
    {
        while (jobs->submit(pool, "a", add_one, &counter, &last) == PLIB_ERROR_CAPACITY)
        {
            jobs->wait_for_owner(pool, "a");
        }
    }

    jobs->wait_for_owner(pool, "a");
    CHECK(counter.value == 20001 && jobs->is_done(pool, last));

    /* The slot has had other jobs since: an old id must not match them. */
    CHECK(jobs->is_done(pool, first) && jobs->is_done(pool, PLIB_JOBS_NONE) && jobs->is_done(pool, UINT64_MAX));
    jobs->destroy(pool);
}

static void test_full(void)
{
    counter_t counter;
    plib_jobs_t *const pool = create_pool(&counter, 1, 3);
    plib_job_t gate = PLIB_JOBS_NONE;
    plib_job_t second = PLIB_JOBS_NONE;

    CHECK(jobs->submit(pool, "gate", wait_at_gate, &counter, &gate) == PLIB_OK);
    CHECK(jobs->submit(pool, "a", add_one, &counter, &second) == PLIB_OK);
    CHECK(jobs->submit(pool, "b", add_one, &counter, NULL) == PLIB_OK);
    CHECK(jobs->submit(pool, "c", add_one, &counter, NULL) == PLIB_ERROR_CAPACITY);
    CHECK(!jobs->is_done(pool, gate));
    open_gate(&counter);
    jobs->wait_for_owner(pool, "a");
    CHECK(jobs->is_done(pool, second));

    /* What is still queued gets done. */
    jobs->destroy(pool);
    CHECK(counter.value == 2);
}

static void mark(void *const user, const int32_t first, const int32_t count)
{
    unsigned char *const marks = (unsigned char *)user;

    for (int32_t index = first; index < first + count; ++index)
    {
        marks[index] += 1;
    }
}

/** @brief A job that splits work itself, on the pool it runs on. */
static void split_inside(void *const user)
{
    static unsigned char marks[4][1000];
    counter_t *const counter = (counter_t *)user;

    plib_os_mutex_lock(&counter->mutex);

    const int number = counter->value++;

    plib_os_mutex_unlock(&counter->mutex);
    memset(marks[number], 0, sizeof(marks[number]));
    jobs->run_parallel(counter->pool, 1000, 10, mark, marks[number]);

    int right = 0;

    for (int index = 0; index < 1000; ++index)
    {
        right += marks[number][index] == 1;
    }

    counter->order[number] = right;
}

static void test_parallel(void)
{
    static unsigned char marks[ITEMS];

    for (int32_t workers = -1; workers <= 8; workers += 3)
    {
        counter_t counter;
        plib_jobs_t *const pool = create_pool(&counter, workers, 4);
        int wrong = 0;

        memset(marks, 0, sizeof(marks));
        CHECK(jobs->run_parallel(pool, ITEMS, 333, mark, marks) == PLIB_OK);

        for (int index = 0; index < ITEMS; ++index)
        {
            wrong += marks[index] != 1;
        }

        CHECK(wrong == 0);
        CHECK(jobs->run_parallel(pool, 0, 10, mark, marks) == PLIB_OK);
        CHECK(jobs->run_parallel(pool, 10, 0, mark, marks) == PLIB_ERROR_INVALID_ARGUMENT);
        jobs->destroy(pool);
    }

    /* Jobs that wait for jobs, with every worker busy waiting. */
    counter_t counter;
    plib_jobs_t *const pool = create_pool(&counter, 2, 0);

    for (int index = 0; index < 4; ++index)
    {
        CHECK(jobs->submit(pool, "split", split_inside, &counter, NULL) == PLIB_OK);
    }

    jobs->wait_for_owner(pool, "split");

    for (int index = 0; index < 4; ++index)
    {
        CHECK(counter.order[index] == 1000);
    }

    jobs->destroy(pool);
}

static void test_bad_calls(void)
{
    counter_t counter;
    plib_jobs_config_t config = { .struct_size = sizeof(config), .worker_count = PLIB_JOBS_MAX_WORKERS + 1 };
    plib_jobs_t *pool = NULL;

    CHECK(jobs->create(core, &config, &pool) == PLIB_ERROR_INVALID_ARGUMENT && pool == NULL);
    CHECK(jobs->create(NULL, &config, &pool) == PLIB_ERROR_INVALID_ARGUMENT);

    pool = create_pool(&counter, PLIB_JOBS_NO_WORKERS, 0);
    CHECK(jobs->submit(pool, "a", add_one, &counter, NULL) == PLIB_OK && counter.value == 1); /* at once */
    CHECK(jobs->submit(pool, "a", NULL, NULL, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(jobs->submit(pool, "a name that is longer than the room for it", add_one, &counter, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    jobs->destroy(pool);

    jobs->destroy(NULL);
    jobs->wait(NULL, 1);
    CHECK(jobs->is_done(NULL, 1));

    config.worker_count = 0;
    CHECK(jobs->create(core, &config, &pool) == PLIB_OK && jobs->get_worker_count(pool) >= 1);
    jobs->destroy(pool);
}

int main(void)
{
    jobs = plib_jobs_get_api();
    core = plib_core_get_api();

    test_many();
    test_full();
    test_parallel();
    test_bad_calls();

    CHECK(get_blocks() == 0);
    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
