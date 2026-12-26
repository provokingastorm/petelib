/**
 * @file test_core.c
 * @brief Checks for petelib's core: memory, log, clock, random streams and
 * published function tables.
 *
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_test_core. Exits with
 * 0 when every check passes.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "petelib_core.h"

static int checks_run = 0;
static int checks_failed = 0;

/** @brief What the host's hooks saw. */
typedef struct test_host_s
{
    int allocated;
    int released;
    int warnings;
    int errors;
    char last_module[64];
    char last_message[200];
} test_host_t;

static void *host_allocate(void *const user, const size_t size)
{
    ((test_host_t *)user)->allocated += 1;
    return malloc(size);
}

static void host_release(void *const user, void *const memory)
{
    ((test_host_t *)user)->released += 1;
    free(memory);
}

static void host_log(void *const user, const plib_log_level_t level, const char *const module, const char *const message)
{
    test_host_t *const host = (test_host_t *)user;

    host->warnings += level == PLIB_LOG_WARNING;
    host->errors += level == PLIB_LOG_ERROR;
    snprintf(host->last_module, sizeof(host->last_module), "%s", module);
    snprintf(host->last_message, sizeof(host->last_message), "%s", message);
}

static plib_core_config_t make_config(test_host_t *const host)
{
    const plib_core_config_t config = {
        .struct_size = sizeof(config),
        .user = host,
        .allocate = host_allocate,
        .release = host_release,
        .log = host_log,
    };

    return config;
}

static void test_memory(void)
{
    printf("memory\n");

    const plib_core_api_t *const core = plib_core_get_api();
    test_host_t host = { 0 };
    const plib_core_config_t config = make_config(&host);
    void *blocks[13];
    bool is_aligned = true;

    CHECK(plib_core_init(&config) == PLIB_OK);

    /* Every alignment, with sizes that don't divide evenly. */
    for (int index = 0; index < 13; ++index)
    {
        const size_t alignment = (size_t)1 << index;
        const size_t size = 7 * (size_t)index + 1;

        blocks[index] = core->allocate(size, alignment, "test");
        is_aligned = is_aligned && blocks[index] != NULL && (uintptr_t)blocks[index] % alignment == 0;

        if (blocks[index] != NULL)
        {
            memset(blocks[index], 0xAB, size);
        }
    }

    CHECK(is_aligned);
    CHECK(host.allocated == 13);

    plib_core_memory_stats_t stats;
    void *const other = core->allocate(100, 0, "other");

    CHECK(other != NULL && (uintptr_t)other % 16 == 0);
    plib_core_get_memory_stats(&stats, NULL);
    CHECK(stats.blocks == 14 && stats.bytes == 7 * 78 + 13 + 100);
    plib_core_get_memory_stats(&stats, "other");
    CHECK(stats.blocks == 1 && stats.bytes == 100);

    /* The settings can't change under memory that is in use. */
    CHECK(plib_core_init(NULL) == PLIB_ERROR_WOULD_BLOCK);

    /* Middle, first and last. */
    core->release(blocks[6]);
    core->release(other);
    core->release(blocks[0]);

    for (int index = 1; index < 13; ++index)
    {
        if (index != 6)
        {
            core->release(blocks[index]);
        }
    }

    core->release(NULL);
    plib_core_get_memory_stats(&stats, NULL);
    CHECK(stats.blocks == 0 && stats.bytes == 0 && stats.peak_bytes == 7 * 78 + 13 + 100);
    CHECK(host.allocated == 14 && host.released == 14);

    /* Refused. */
    CHECK(core->allocate(8, 3, "test") == NULL);
    CHECK(core->allocate(SIZE_MAX, 0, "test") == NULL);
    CHECK(core->allocate(SIZE_MAX - 64, 0, "test") == NULL);
    CHECK(core->allocate(SIZE_MAX / 2, 0, "test") == NULL);
    CHECK(core->allocate(1, (SIZE_MAX / 2) + 1, "test") == NULL);
    CHECK(host.allocated == 14);

    CHECK(plib_core_shutdown() == 0);
}

static void test_budget(void)
{
    printf("budget\n");

    const plib_core_api_t *const core = plib_core_get_api();
    test_host_t host = { 0 };
    plib_core_config_t config = make_config(&host);

    config.memory_budget = 100;
    CHECK(plib_core_init(&config) == PLIB_OK);

    void *const most = core->allocate(60, 0, "test");

    CHECK(most != NULL);
    CHECK(core->allocate(41, 0, "test") == NULL);

    void *const rest = core->allocate(40, 0, "test");

    CHECK(rest != NULL);
    core->release(most);
    core->release(rest);
    CHECK(plib_core_shutdown() == 0);
}

static void test_leak_report(void)
{
    printf("leak report\n");

    const plib_core_api_t *const core = plib_core_get_api();
    test_host_t host = { 0 };
    const plib_core_config_t config = make_config(&host);
    char owner[] = "leaky";

    CHECK(plib_core_init(&config) == PLIB_OK);

    void *const leak = core->allocate(24, 0, owner);

    owner[0] = 'X'; /* as if the owner's library was unloaded */
    CHECK(plib_core_shutdown() == 1);
    CHECK(host.warnings == 1);
    CHECK(strcmp(host.last_module, "leaky") == 0);
    CHECK(strstr(host.last_message, "24 bytes") != NULL);

    /* It still goes back to the allocator it came from. */
    core->release(leak);
    CHECK(host.released == 1);
    CHECK(plib_core_shutdown() == 0);
}

static void test_config(void)
{
    printf("config\n");

    test_host_t host = { 0 };
    const plib_core_config_t good = make_config(&host);

    CHECK(plib_core_init(&good) == PLIB_OK); /* to catch the messages */

    plib_core_config_t config = make_config(&host);

    config.release = NULL;
    CHECK(plib_core_init(&config) == PLIB_ERROR_INVALID_ARGUMENT);
    config = make_config(&host);
    config.struct_size = 0;
    CHECK(plib_core_init(&config) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(host.errors == 2);
    CHECK(strcmp(host.last_module, "core") == 0);
    CHECK(plib_core_shutdown() == 0);
}

static void test_published_apis(void)
{
    printf("published function tables\n");

    static const int first = 1;
    static const int second = 2;
    const plib_core_api_t *const core = plib_core_get_api();
    test_host_t host = { 0 };
    const plib_core_config_t config = make_config(&host);

    CHECK(plib_core_init(&config) == PLIB_OK);
    CHECK(core->find_api("plib.test", 1, 0) == NULL);
    CHECK(plib_core_publish_api("plib.test", 1, 3, &first) == PLIB_OK);
    CHECK(core->find_api("plib.test", 1, 0) == &first);
    CHECK(core->find_api("plib.test", 1, 3) == &first);
    CHECK(core->find_api("plib.test", 1, 4) == NULL); /* too old */
    CHECK(core->find_api("plib.test", 2, 0) == NULL); /* other interface */
    CHECK(core->find_api("plib.tes", 1, 0) == NULL);
    CHECK(core->find_api(NULL, 1, 0) == NULL);

    /* Two major versions side by side; the same one is replaced. */
    CHECK(plib_core_publish_api("plib.test", 2, 0, &second) == PLIB_OK);
    CHECK(core->find_api("plib.test", 1, 0) == &first);
    CHECK(core->find_api("plib.test", 2, 0) == &second);
    CHECK(plib_core_publish_api("plib.test", 1, 4, &second) == PLIB_OK);
    CHECK(core->find_api("plib.test", 1, 4) == &second);

    CHECK(plib_core_withdraw_api("plib.test") == PLIB_OK);
    CHECK(core->find_api("plib.test", 1, 0) == NULL && core->find_api("plib.test", 2, 0) == NULL);
    CHECK(plib_core_withdraw_api("plib.test") == PLIB_ERROR_NOT_FOUND);

    CHECK(plib_core_publish_api("", 1, 0, &first) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(plib_core_publish_api("plib.test", 1, 0, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(plib_core_publish_api("a name that is much too long for this", 1, 0, &first) == PLIB_ERROR_INVALID_ARGUMENT);

    bool is_published = true;

    for (int index = 0; index < PLIB_CORE_MAX_APIS; ++index)
    {
        is_published = is_published && plib_core_publish_api("plib.many", (uint16_t)index, 0, &first) == PLIB_OK;
    }

    CHECK(is_published);
    CHECK(plib_core_publish_api("plib.one_more", 1, 0, &first) == PLIB_ERROR_CAPACITY);
    CHECK(plib_core_shutdown() == 0);
    CHECK(core->find_api("plib.many", 0, 0) == NULL);
}

static void test_random_and_time(void)
{
    printf("random and time\n");

    const plib_core_api_t *const core = plib_core_get_api();
    uint64_t stream = 0;
    uint64_t same = 0;
    uint64_t next = 1;

    /* The reference SplitMix64 starts at seed 0 with E220A8397B1DCDAF, 6E789E6AA1B965F4. */
    CHECK(core->random_u32(&stream) == 0xE220A839u);
    CHECK(core->random_u32(&stream) == 0x6E789E6Au);
    CHECK(core->random_u32(&same) == 0xE220A839u);
    CHECK(core->random_u32(&next) != 0xE220A839u);
    CHECK(core->random_u32(NULL) == 0);

    const double before = core->time_seconds();
    double after = core->time_seconds();
    const bool is_forward = after >= before;

    for (long spins = 0; after == before && spins < 100000000L; ++spins)
    {
        after = core->time_seconds();
    }

    CHECK(is_forward && after > before && after - before < 5.0);
}

static void test_result_texts(void)
{
    printf("result texts\n");

    bool has_text = true;

    for (int result = PLIB_OK; result <= PLIB_ERROR_PLATFORM; ++result)
    {
        has_text = has_text && strcmp(plib_result_get_text((plib_result_t)result), "unknown result") != 0;
    }

    CHECK(has_text);
    CHECK(strcmp(plib_result_get_text(PLIB_ERROR_OUT_OF_MEMORY), "out of memory") == 0);
}

int main(void)
{
    test_memory();
    test_budget();
    test_leak_report();
    test_config();
    test_published_apis();
    test_random_and_time();
    test_result_texts();

    printf("%d checks, %d failed\n", checks_run, checks_failed);
    return (checks_failed == 0) ? 0 : 1;
}
