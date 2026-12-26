/**
 * @file test_profiler.c
 * @brief Checks for the profiler, with a clock that the test turns.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "petelib_core.h"
#include "petelib_jobs_api.h"
#include "petelib_os.h"
#include "petelib_profiler_api.h"

#include "check.h"

#define TRACE_PATH "petelib_test_trace.json"

static int checks_run = 0;
static int checks_failed = 0;

static const plib_profiler_api_t *profiler = NULL;
static plib_core_api_t core; /**< the real one, but for the clock */
static double now = 100.0;

static double read_clock(void)
{
    return now;
}

static void ignore_log(void *const user, const plib_log_level_t level, const char *const module, const char *const message)
{
    (void)level;
    (void)module;
    (void)message;

    *(int *)user += 1;
}

static bool is_near(const float left, const float right)
{
    return fabsf(left - right) < 0.01f;
}

static plib_profiler_zone_t find_zone(const plib_profiler_t *const marks, const char *const name)
{
    plib_profiler_zone_t zone = { .struct_size = sizeof(zone) };

    for (int32_t index = 0; index < profiler->get_zone_count(marks); ++index)
    {
        if (profiler->get_zone(marks, index, &zone) == PLIB_OK && strcmp(zone.name, name) == 0)
        {
            return zone;
        }
    }

    memset(&zone, 0, sizeof(zone));
    return zone;
}

/** @brief One frame: 10 ms, of which enemies take 6 in two calls, with a path of 1 ms in each. */
static void run_frame(plib_profiler_t *const marks)
{
    for (int call = 0; call < 2; ++call)
    {
        profiler->begin(marks, "enemies");
        now += 0.002;
        profiler->begin(marks, "path");
        now += 0.001;
        profiler->end(marks);
        profiler->end(marks);
    }

    now += 0.004;
    profiler->next_frame(marks);
}

static void test_zones(plib_profiler_t *const marks)
{
    plib_profiler_zone_t zone = { .struct_size = sizeof(zone) };

    CHECK(profiler->get_zone_count(marks) == 0);
    run_frame(marks);
    CHECK(profiler->get_zone_count(marks) == 3);
    CHECK(profiler->get_zone(marks, 0, &zone) == PLIB_OK && strcmp(zone.name, "frame") == 0 && is_near(zone.last_milliseconds, 10.0f));

    zone = find_zone(marks, "enemies");
    CHECK(zone.call_count == 2 && zone.depth == 0 && is_near(zone.last_milliseconds, 6.0f) && is_near(zone.average_milliseconds, 6.0f));

    zone = find_zone(marks, "path");
    CHECK(zone.call_count == 2 && zone.depth == 1 && is_near(zone.last_milliseconds, 2.0f));

    /* A frame without them: the average falls slowly, the peak stays. */
    now += 0.010;
    profiler->next_frame(marks);

    zone = find_zone(marks, "enemies");
    CHECK(zone.call_count == 0 && is_near(zone.last_milliseconds, 0.0f));
    CHECK(zone.average_milliseconds > 5.0f && zone.average_milliseconds < 6.0f && is_near(zone.peak_milliseconds, 6.0f));

    /* In the end they leave the list. */
    for (int frame = 0; frame < 130; ++frame)
    {
        now += 0.010;
        profiler->next_frame(marks);
    }

    CHECK(profiler->get_zone_count(marks) == 1);
    CHECK(profiler->get_zone(marks, 1, &zone) == PLIB_ERROR_INVALID_ARGUMENT);
}

static void test_mistakes(plib_profiler_t *const marks)
{
    char name[32];

    profiler->end(marks); /* without a begin */
    profiler->begin(marks, NULL);
    profiler->end(marks);

    /* Deeper than there is room for, and out again. */
    for (int depth = 0; depth < PLIB_PROFILER_MAX_DEPTH + 10; ++depth)
    {
        profiler->begin(marks, "deep");
    }

    for (int depth = 0; depth < PLIB_PROFILER_MAX_DEPTH + 10; ++depth)
    {
        profiler->end(marks);
    }

    profiler->begin(marks, "after");
    now += 0.001;
    profiler->end(marks);

    /* More names than there is room for. */
    for (int index = 0; index < PLIB_PROFILER_MAX_ZONES + 50; ++index)
    {
        snprintf(name, sizeof(name), "name %d", index);
        profiler->begin(marks, name);
        profiler->end(marks);
    }

    profiler->next_frame(marks);
    CHECK(find_zone(marks, "deep").call_count == PLIB_PROFILER_MAX_DEPTH);
    CHECK(is_near(find_zone(marks, "after").last_milliseconds, 1.0f) && find_zone(marks, "after").depth == 0);
    CHECK(profiler->get_zone_count(marks) == PLIB_PROFILER_MAX_ZONES - 2); /* two went idle before */

    /* Marks may stay in a shipped game, where there is no profiler. */
    profiler->begin(NULL, "x");
    profiler->end(NULL);
    profiler->next_frame(NULL);
    profiler->set_thread_name(NULL, "x");
    profiler->destroy(NULL);
    CHECK(profiler->get_zone_count(NULL) == 0);
    CHECK(profiler->write_trace(NULL, TRACE_PATH) == PLIB_ERROR_INVALID_ARGUMENT);
}

static int count_text(const char *text, const char *const part)
{
    int count = 0;

    for (const char *found = strstr(text, part); found != NULL; found = strstr(found + 1, part))
    {
        count += 1;
    }

    return count;
}

static void test_trace(void)
{
    const plib_profiler_config_t config = { .struct_size = sizeof(config), .event_capacity = 4 };
    plib_profiler_t *marks = NULL;
    void *data = NULL;
    size_t size = 0;

    CHECK(profiler->create(&core, &config, &marks) == PLIB_OK);
    CHECK(profiler->write_trace(marks, TRACE_PATH) == PLIB_ERROR_NOT_FOUND);
    profiler->set_thread_name(marks, "the \"main\" thread");

    for (int index = 0; index < 6; ++index)
    {
        now += 0.001;
        profiler->begin(marks, (index < 2) ? "old" : "new");
        now += 0.0025;
        profiler->end(marks);
    }

    CHECK(profiler->write_trace(marks, TRACE_PATH) == PLIB_OK);
    CHECK(plib_os_read_file(&core, "test", TRACE_PATH, 100000, &data, &size) == PLIB_OK);

    const char *const text = (const char *)data;

    CHECK(count_text(text, "\"old\"") == 0 && count_text(text, "\"new\"") == 4); /* the newest stay */
    CHECK(count_text(text, "the _main_ thread") == 1);
    CHECK(count_text(text, "\"ts\":8000.000,\"dur\":2500.000}") == 1);
    CHECK(count_text(text, "},\n]") == 0 && strcmp(text + size - 4, "\n]}\n") == 0);
    core.release(data);
    plib_os_remove_file(TRACE_PATH);
    profiler->destroy(marks);
}

static void mark_range(void *const user, const int32_t first, const int32_t count)
{
    for (int32_t index = first; index < first + count; ++index)
    {
        profiler->begin((plib_profiler_t *)user, "job");
        profiler->begin((plib_profiler_t *)user, "part");
        profiler->end((plib_profiler_t *)user);
        profiler->end((plib_profiler_t *)user);
    }
}

static void test_threads(void)
{
    const plib_jobs_api_t *const jobs = plib_jobs_get_api();
    const plib_jobs_config_t config = { .struct_size = sizeof(config), .worker_count = 4 };
    plib_profiler_t *marks = NULL;
    plib_jobs_t *pool = NULL;

    CHECK(profiler->create(&core, NULL, &marks) == PLIB_OK);
    CHECK(jobs->create(&core, &config, &pool) == PLIB_OK);
    profiler->begin(marks, "all"); /* the jobs on this thread are inside it; the others are not */
    CHECK(jobs->run_parallel(pool, 5000, 50, mark_range, marks) == PLIB_OK);
    profiler->end(marks);
    jobs->destroy(pool);
    profiler->next_frame(marks);
    CHECK(find_zone(marks, "job").call_count == 5000 && find_zone(marks, "part").call_count == 5000 && find_zone(marks, "all").call_count == 1);
    profiler->destroy(marks);
}

int main(void)
{
    int log_lines = 0;
    const plib_core_config_t config = { .struct_size = sizeof(config), .user = &log_lines, .log = ignore_log };
    const plib_profiler_config_t bad_config = { .struct_size = sizeof(bad_config), .event_capacity = -1 };
    plib_profiler_t *marks = NULL;
    plib_profiler_t *refused = NULL;

    plib_core_init(&config);

    core = *plib_core_get_api();
    core.time_seconds = read_clock;
    profiler = plib_profiler_get_api();

    CHECK(profiler->create(&core, NULL, &marks) == PLIB_OK);
    test_zones(marks);
    test_mistakes(marks);
    CHECK(log_lines == 1); /* once, however many marks are left out */
    CHECK(profiler->create(&core, &bad_config, &refused) == PLIB_ERROR_INVALID_ARGUMENT && refused == NULL);
    profiler->destroy(marks);
    test_trace();
    test_threads();
    CHECK(plib_core_shutdown() == 0);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return checks_failed != 0;
}
