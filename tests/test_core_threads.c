/**
 * @file test_core_threads.c
 * @brief Allocates from the core on several threads at once.
 *
 * Doesn't include raylib.h, which clashes with windows.h.
 */

#include <stdio.h>
#include <string.h>

#include "check.h"
#include "petelib_core.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#endif

#define THREAD_COUNT 4
#define ROUNDS 20000
#define KEPT 16

static int checks_run = 0;
static int checks_failed = 0;

/** @brief Fills blocks with the thread's own number.  @return How many were damaged. */
static int use_memory(const int number)
{
    const plib_core_api_t *const core = plib_core_get_api();
    unsigned char *blocks[KEPT] = { NULL };
    int damaged = 0;

    for (int round = 0; round < ROUNDS + KEPT; ++round)
    {
        const int slot = round % KEPT;
        const size_t size = 1 + (size_t)(round * 7 % 100);

        if (blocks[slot] != NULL)
        {
            damaged += blocks[slot][0] != (unsigned char)number;
        }

        core->release(blocks[slot]);
        blocks[slot] = (round < ROUNDS) ? (unsigned char *)core->allocate(size, 0, "threads") : NULL;

        if (blocks[slot] != NULL)
        {
            memset(blocks[slot], number, size);
        }
    }

    return damaged;
}

typedef struct job_s
{
    int number;
    int damaged;
} job_t;

#if defined(_WIN32)
static DWORD WINAPI run_job(void *const argument)
{
    ((job_t *)argument)->damaged = use_memory(((job_t *)argument)->number);
    return 0;
}
#else
static void *run_job(void *const argument)
{
    ((job_t *)argument)->damaged = use_memory(((job_t *)argument)->number);
    return NULL;
}
#endif

int main(void)
{
    job_t jobs[THREAD_COUNT];
    plib_core_memory_stats_t stats;
#if defined(_WIN32)
    HANDLE threads[THREAD_COUNT];
#else
    pthread_t threads[THREAD_COUNT];
#endif

    for (int index = 0; index < THREAD_COUNT; ++index)
    {
        jobs[index].number = index + 1;
        jobs[index].damaged = -1;
#if defined(_WIN32)
        threads[index] = CreateThread(NULL, 0, run_job, &jobs[index], 0, NULL);
        CHECK(threads[index] != NULL);
#else
        CHECK(pthread_create(&threads[index], NULL, run_job, &jobs[index]) == 0);
#endif
    }

    for (int index = 0; index < THREAD_COUNT; ++index)
    {
#if defined(_WIN32)
        WaitForSingleObject(threads[index], INFINITE);
        CloseHandle(threads[index]);
#else
        pthread_join(threads[index], NULL);
#endif
        CHECK(jobs[index].damaged == 0);
    }

    plib_core_get_memory_stats(&stats, NULL);
    CHECK(stats.blocks == 0 && stats.bytes == 0);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
