/**
 * @file test_plugin.c
 * @brief Checks for petelib's plugin registry (static plugins).
 *
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_test_plugin. Exits
 * with 0 when every check passes.
 */

#include <stdio.h>
#include <string.h>

#include "check.h"
#include "petelib.h"

static int checks_run = 0;
static int checks_failed = 0;

/** @brief The host: a log of hook calls, plus a services table. */
typedef struct test_host_s
{
    char log[64];
    int log_length;
    bool fail_load_of_b;
} test_host_t;

typedef struct test_services_s
{
    int (*add)(int left, int right);
} test_services_t;

static int services_add(const int left, const int right)
{
    return left + right;
}

static const test_services_t services = { services_add };

static void record(const plib_plugin_context_t *const context, const char letter)
{
    test_host_t *const host = (test_host_t *)context->host;

    if (host->log_length < (int)sizeof(host->log) - 1)
    {
        host->log[host->log_length] = letter;
        host->log_length += 1;
        host->log[host->log_length] = '\0';
    }
}

/** @brief Plugin APIs: each just reports a number. */
typedef struct test_api_s
{
    int (*value)(void);
} test_api_t;

static int value_a(void)
{
    return 1;
}
static int value_b(void)
{
    return 2;
}

static const test_api_t api_a = { value_a };
static const test_api_t api_b = { value_b };

typedef struct test_state_s
{
    int loads;
    int sum;
} test_state_t;

static bool load_a(const plib_plugin_context_t *const context)
{
    record(context, 'A');
    return true;
}

static void unload_a(const plib_plugin_context_t *const context)
{
    record(context, 'a');
}

/** @brief B needs A: it can reach A's API and the host services while loading. */
static bool load_b(const plib_plugin_context_t *const context)
{
    record(context, 'B');

    const test_api_t *const required_api = (const test_api_t *)plib_plugin_get_api(context->registry, "a", 1);
    const test_services_t *const host_services = (const test_services_t *)context->host_services;
    test_state_t *const state = (test_state_t *)context->state;

    if (required_api == NULL || state == NULL || state->loads != 0)
    {
        return false;
    }

    state->loads += 1;
    state->sum = host_services->add(required_api->value(), 10);
    return !((test_host_t *)context->host)->fail_load_of_b;
}

static void unload_b(const plib_plugin_context_t *const context)
{
    record(context, 'b');
}

static const plib_plugin_desc_t desc_a = { .abi_version = PLIB_PLUGIN_ABI_VERSION, .name = "a", .version = 2, .api = &api_a, .load = load_a, .unload = unload_a };

static const plib_plugin_desc_t desc_b =
{
    .abi_version = PLIB_PLUGIN_ABI_VERSION,
    .name = "b",
    .version = 1,
    .api = &api_b,
    .state_size = sizeof(test_state_t),
    .requirements =
    {
        {
            "a", 2
        }
    }
    ,
    .load = load_b,
    .unload = unload_b,
};

static const plib_plugin_desc_t desc_needs_new_a = { .abi_version = PLIB_PLUGIN_ABI_VERSION, .name = "c", .version = 1, .requirements = { { "a", 3 } } };

static const plib_plugin_desc_t desc_needs_missing = { .abi_version = PLIB_PLUGIN_ABI_VERSION, .name = "d", .version = 1, .requirements = { { "nobody", 1 } } };

static const plib_plugin_desc_t desc_wrong_abi = { .abi_version = 99, .name = "e" };

static const plib_plugin_desc_t desc_loop_x = { .abi_version = PLIB_PLUGIN_ABI_VERSION, .name = "x", .requirements = { { "y", 0 } } };

static const plib_plugin_desc_t desc_loop_y = { .abi_version = PLIB_PLUGIN_ABI_VERSION, .name = "y", .requirements = { { "x", 0 } } };

static plib_plugin_registry_t registry;

static void test_order_state_and_lookup(void)
{
    test_host_t host = { 0 };

    plib_plugin_registry_init(&registry, &host, &services, 1);

    /* Added out of order: B must still start after A. */
    CHECK(plib_plugin_add_static(&registry, &desc_b) != NULL);
    CHECK(plib_plugin_add_static(&registry, &desc_a) != NULL);
    CHECK(plib_plugin_add_static(&registry, &desc_a) == NULL); /* duplicate */
    CHECK(plib_plugin_get_api(&registry, "a", 0) == NULL);     /* not started */

    CHECK(plib_plugin_start_all(&registry));
    CHECK(strcmp(host.log, "AB") == 0);
    CHECK(plib_plugin_get_api(&registry, "a", 2) == &api_a);
    CHECK(plib_plugin_get_api(&registry, "a", 3) == NULL); /* too old */
    CHECK(plib_plugin_get_api(&registry, "zzz", 0) == NULL);

    plib_plugin_t *const plugin_b = plib_plugin_find(&registry, "b");

    CHECK(plugin_b != NULL && plugin_b->source == PLIB_PLUGIN_SOURCE_STATIC);

    const test_state_t *const state = (const test_state_t *)plugin_b->context.state;

    CHECK(state != NULL && state->loads == 1 && state->sum == 11);
    CHECK(plib_plugin_add_static(&registry, &desc_needs_new_a) == NULL); /* started */

    plib_plugin_stop_all(&registry);
    CHECK(strcmp(host.log, "ABba") == 0);
    CHECK(registry.plugin_count == 0);
}

static void test_requirement_failures(void)
{
    test_host_t host = { 0 };

    plib_plugin_registry_init(&registry, &host, NULL, 0);
    CHECK(plib_plugin_add_static(&registry, &desc_wrong_abi) == NULL);
    CHECK(strstr(plib_plugin_get_error(&registry), "ABI") != NULL);

    CHECK(plib_plugin_add_static(&registry, &desc_a) != NULL);
    CHECK(plib_plugin_add_static(&registry, &desc_needs_new_a) != NULL);
    CHECK(!plib_plugin_start_all(&registry));
    CHECK(strstr(plib_plugin_get_error(&registry), "version 3") != NULL);
    CHECK(host.log_length == 0); /* nothing loaded */
    plib_plugin_stop_all(&registry);

    CHECK(plib_plugin_add_static(&registry, &desc_needs_missing) != NULL);
    CHECK(!plib_plugin_start_all(&registry));
    CHECK(strstr(plib_plugin_get_error(&registry), "missing") != NULL);
    plib_plugin_stop_all(&registry);

    CHECK(plib_plugin_add_static(&registry, &desc_loop_x) != NULL);
    CHECK(plib_plugin_add_static(&registry, &desc_loop_y) != NULL);
    CHECK(!plib_plugin_start_all(&registry));
    CHECK(strstr(plib_plugin_get_error(&registry), "cycle") != NULL);
    plib_plugin_stop_all(&registry);
}

static void test_failed_load_unwinds(void)
{
    test_host_t host = { 0 };

    host.fail_load_of_b = true;

    plib_plugin_registry_init(&registry, &host, &services, 1);
    CHECK(plib_plugin_add_static(&registry, &desc_a) != NULL);
    CHECK(plib_plugin_add_static(&registry, &desc_b) != NULL);
    CHECK(!plib_plugin_start_all(&registry));
    CHECK(strcmp(host.log, "ABa") == 0); /* A unloaded again, B never was */
    CHECK(registry.started_count == 0);
    CHECK(plib_plugin_get_api(&registry, "a", 0) == NULL);
    plib_plugin_stop_all(&registry);
    CHECK(strcmp(host.log, "ABa") == 0); /* nothing unloaded twice */
}

static void test_missing_library(void)
{
    test_host_t host = { 0 };

    plib_plugin_registry_init(&registry, &host, NULL, 0);
    CHECK(plib_plugin_add_library(&registry, "no_such_plugin_library.dll", true) == NULL);
#if defined(PETELIB_NO_HOT_RELOAD)
    CHECK(strstr(plib_plugin_get_error(&registry), "without hot reload") != NULL);
#else
    CHECK(strstr(plib_plugin_get_error(&registry), "not found") != NULL);
#endif
    CHECK(registry.plugin_count == 0);

    int failures = -1;

    CHECK(plib_plugin_poll(&registry, &failures) == 0 && failures == 0);
}

static int v2_starts = 0;
static const plib_navigation_api_v2_t *found_navigation = NULL;

static plib_result_t start_v2_user(const plib_plugin_context_v2_t *const context)
{
    v2_starts += 1;
    found_navigation = (const plib_navigation_api_v2_t *)context->find_api(context, PLIB_NAVIGATION_API_NAME, PLIB_NAVIGATION_API_MAJOR, 0);

    return (found_navigation != NULL && context->core != NULL) ? PLIB_OK : PLIB_ERROR_NOT_FOUND;
}

/** @brief Version 2 plugins compiled into the program, next to a version 1 one. */
static void test_static_v2(void)
{
    static const plib_plugin_requirement_v2_t needs_both[] = {
        { PLIB_NAVIGATION_API_NAME, PLIB_NAVIGATION_API_MAJOR, 0 },
        { "a", 2, 0 },
    };
    static const plib_plugin_requirement_v2_t needs_newer[] = {
        { PLIB_NAVIGATION_API_NAME, PLIB_NAVIGATION_API_MAJOR, 99 },
    };
    test_host_t host = { 0 };
    plib_plugin_desc_v2_t user = {
        .abi_version = PLIB_PLUGIN_ABI_VERSION_2,
        .struct_size = sizeof(user),
        .name = "user",
        .requirements = needs_both,
        .requirement_count = 2,
        .start = start_v2_user,
    };

    plib_plugin_registry_init(&registry, &host, NULL, 0);
    CHECK(plib_plugin_add_static_v2(&registry, &user) != NULL);
    CHECK(plib_plugin_add_static_v2(&registry, plib_navigation_get_plugin_desc_v2()) != NULL);
    CHECK(plib_plugin_add_static(&registry, &desc_a) != NULL);
    CHECK(plib_plugin_start_all(&registry));
    CHECK(v2_starts == 1 && found_navigation != NULL && found_navigation->struct_size == plib_navigation_get_api_v2()->struct_size);
    CHECK(plib_plugin_find_api(&registry, PLIB_NAVIGATION_API_NAME, PLIB_NAVIGATION_API_MAJOR, 0) == found_navigation);
    CHECK(plib_plugin_find_api(&registry, PLIB_NAVIGATION_API_NAME, PLIB_NAVIGATION_API_MAJOR + 1, 0) == NULL);
    CHECK(plib_plugin_find_api(&registry, "a", 2, 0) == NULL); /* version 1 has no table */
    CHECK(!plib_plugin_reload(&registry, "a") && !plib_plugin_reload(&registry, NULL));
    plib_plugin_stop_all(&registry);

    /* Too new a requirement. */
    user.requirements = needs_newer;
    user.requirement_count = 1;
    plib_plugin_registry_init(&registry, NULL, NULL, 0);
    CHECK(plib_plugin_add_static_v2(&registry, &user) != NULL);
    CHECK(plib_plugin_add_static_v2(&registry, plib_navigation_get_plugin_desc_v2()) != NULL);
    CHECK(!plib_plugin_start_all(&registry) && v2_starts == 1);

    /* Bad descriptors. */
    plib_plugin_registry_init(&registry, NULL, NULL, 0);
    CHECK(plib_plugin_add_static_v2(&registry, NULL) == NULL);
    user.requirements = NULL;
    CHECK(plib_plugin_add_static_v2(&registry, &user) == NULL);
    user.requirement_count = 0;
    user.api_size = 16;
    CHECK(plib_plugin_add_static_v2(&registry, &user) == NULL);
    user.api_size = 0;
    user.struct_size = 8;
    CHECK(plib_plugin_add_static_v2(&registry, &user) == NULL);

    plib_core_memory_stats_t stats;

    plib_core_get_memory_stats(&stats, NULL);
    CHECK(stats.blocks == 0);
}

int main(void)
{
    test_order_state_and_lookup();
    test_requirement_failures();
    test_failed_load_unwinds();
    test_missing_library();

    test_static_v2();

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
