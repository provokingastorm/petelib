/*
 * test_plugin.c - checks for petelib's plugin registry (static plugins).
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_test_plugin.
 * Exits with 0 when every check passes.
 */

#include <stdio.h>
#include <string.h>

#include "petelib_plugin.h"

static int checks_run = 0;
static int checks_failed = 0;

#define CHECK(condition)                                                                           \
    do                                                                                             \
    {                                                                                              \
        checks_run += 1;                                                                           \
        if (!(condition))                                                                          \
        {                                                                                          \
            checks_failed += 1;                                                                    \
            printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);                        \
        }                                                                                          \
    } while (0)

/* The host: a log of hook calls, plus a services table. */
typedef struct test_host_s
{
    char log[64];
    int log_length;
    bool fail_load_of_b;
}
test_host_t;

typedef struct test_services_s
{
    int (*add)(int a, int b);
}
test_services_t;

static int services_add(const int a, const int b)
{
    return a + b;
}

static const test_services_t services =
{
    services_add
}
;

static void record(const pl_plugin_context_t *const context, const char letter)
{
    test_host_t *const host = (test_host_t *)context->host;
    if (host->log_length < (int)sizeof(host->log) - 1)
    {
        host->log[host->log_length] = letter;
        host->log_length += 1;
        host->log[host->log_length] = '\0';
    }
}

/* Plugin APIs: each just reports a number. */
typedef struct test_api_s
{
    int (*value)(void);
}
test_api_t;

static int value_a(void)
{
    return 1;
}
static int value_b(void)
{
    return 2;
}

static const test_api_t api_a =
{
    value_a
}
;
static const test_api_t api_b =
{
    value_b
}
;

typedef struct test_state_s
{
    int loads;
    int sum;
}
test_state_t;

static bool load_a(const pl_plugin_context_t *const context)
{
    record(context, 'A');
    return true;
}

static void unload_a(const pl_plugin_context_t *const context)
{
    record(context, 'a');
}

/* B needs A: it can reach A's API and the host services while loading. */
static bool load_b(const pl_plugin_context_t *const context)
{
    record(context, 'B');
    const test_api_t *const a = (const test_api_t *)pl_plugin_get_api(context->registry, "a", 1);
    const test_services_t *const host_services = (const test_services_t *)context->host_services;
    test_state_t *const state = (test_state_t *)context->state;
    if (a == NULL || state == NULL || state->loads != 0)
    {
        return false;
    }
    state->loads += 1;
    state->sum = host_services->add(a->value(), 10);
    return !((test_host_t *)context->host)->fail_load_of_b;
}

static void unload_b(const pl_plugin_context_t *const context)
{
    record(context, 'b');
}

static const pl_plugin_desc_t desc_a =
{
    .abi_version = PL_PLUGIN_ABI_VERSION,
    .name = "a",
    .version = 2,
    .api = &api_a,
    .load = load_a,
    .unload = unload_a,
}
;

static const pl_plugin_desc_t desc_b =
{
    .abi_version = PL_PLUGIN_ABI_VERSION,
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
}
;

static const pl_plugin_desc_t desc_needs_new_a =
{
    .abi_version = PL_PLUGIN_ABI_VERSION,
    .name = "c",
    .version = 1,
    .requirements =
    {
        {
            "a", 3
        }
    }
    ,
}
;

static const pl_plugin_desc_t desc_needs_missing =
{
    .abi_version = PL_PLUGIN_ABI_VERSION,
    .name = "d",
    .version = 1,
    .requirements =
    {
        {
            "nobody", 1
        }
    }
    ,
}
;

static const pl_plugin_desc_t desc_wrong_abi =
{
    .abi_version = PL_PLUGIN_ABI_VERSION + 1,
    .name = "e",
}
;

static const pl_plugin_desc_t desc_loop_x =
{
    .abi_version = PL_PLUGIN_ABI_VERSION,
    .name = "x",
    .requirements =
    {
        {
            "y", 0
        }
    }
    ,
}
;

static const pl_plugin_desc_t desc_loop_y =
{
    .abi_version = PL_PLUGIN_ABI_VERSION,
    .name = "y",
    .requirements =
    {
        {
            "x", 0
        }
    }
    ,
}
;

static pl_plugin_registry_t registry;

static void test_order_state_and_lookup(void)
{
    test_host_t host =
    {
        0
    }
    ;
    pl_plugin_registry_init(&registry, &host, &services, 1);

    /* Added out of order: B must still start after A. */
    CHECK(pl_plugin_add_static(&registry, &desc_b) != NULL);
    CHECK(pl_plugin_add_static(&registry, &desc_a) != NULL);
    CHECK(pl_plugin_add_static(&registry, &desc_a) == NULL); /* duplicate */
    CHECK(pl_plugin_get_api(&registry, "a", 0) == NULL);     /* not started */

    CHECK(pl_plugin_start_all(&registry));
    CHECK(strcmp(host.log, "AB") == 0);
    CHECK(pl_plugin_get_api(&registry, "a", 2) == &api_a);
    CHECK(pl_plugin_get_api(&registry, "a", 3) == NULL); /* too old */
    CHECK(pl_plugin_get_api(&registry, "zzz", 0) == NULL);

    pl_plugin_t *const b = pl_plugin_find(&registry, "b");
    CHECK(b != NULL && b->source == PL_PLUGIN_SOURCE_STATIC);
    const test_state_t *const state = (const test_state_t *)b->context.state;
    CHECK(state != NULL && state->loads == 1 && state->sum == 11);
    CHECK(pl_plugin_add_static(&registry, &desc_needs_new_a) == NULL); /* started */

    pl_plugin_stop_all(&registry);
    CHECK(strcmp(host.log, "ABba") == 0);
    CHECK(registry.plugin_count == 0);
}

static void test_requirement_failures(void)
{
    test_host_t host =
    {
        0
    }
    ;

    pl_plugin_registry_init(&registry, &host, NULL, 0);
    CHECK(pl_plugin_add_static(&registry, &desc_wrong_abi) == NULL);
    CHECK(strstr(pl_plugin_get_error(&registry), "ABI") != NULL);

    CHECK(pl_plugin_add_static(&registry, &desc_a) != NULL);
    CHECK(pl_plugin_add_static(&registry, &desc_needs_new_a) != NULL);
    CHECK(!pl_plugin_start_all(&registry));
    CHECK(strstr(pl_plugin_get_error(&registry), "version 3") != NULL);
    CHECK(host.log_length == 0); /* nothing loaded */
    pl_plugin_stop_all(&registry);

    CHECK(pl_plugin_add_static(&registry, &desc_needs_missing) != NULL);
    CHECK(!pl_plugin_start_all(&registry));
    CHECK(strstr(pl_plugin_get_error(&registry), "missing") != NULL);
    pl_plugin_stop_all(&registry);

    CHECK(pl_plugin_add_static(&registry, &desc_loop_x) != NULL);
    CHECK(pl_plugin_add_static(&registry, &desc_loop_y) != NULL);
    CHECK(!pl_plugin_start_all(&registry));
    CHECK(strstr(pl_plugin_get_error(&registry), "cycle") != NULL);
    pl_plugin_stop_all(&registry);
}

static void test_failed_load_unwinds(void)
{
    test_host_t host =
    {
        0
    }
    ;
    host.fail_load_of_b = true;
    pl_plugin_registry_init(&registry, &host, &services, 1);
    CHECK(pl_plugin_add_static(&registry, &desc_a) != NULL);
    CHECK(pl_plugin_add_static(&registry, &desc_b) != NULL);
    CHECK(!pl_plugin_start_all(&registry));
    CHECK(strcmp(host.log, "ABa") == 0); /* A unloaded again, B never was */
    CHECK(registry.started_count == 0);
    CHECK(pl_plugin_get_api(&registry, "a", 0) == NULL);
    pl_plugin_stop_all(&registry);
    CHECK(strcmp(host.log, "ABa") == 0); /* nothing unloaded twice */
}

static void test_missing_library(void)
{
    test_host_t host =
    {
        0
    }
    ;
    pl_plugin_registry_init(&registry, &host, NULL, 0);
    CHECK(pl_plugin_add_library(&registry, "no_such_plugin_library.dll", true) == NULL);
    CHECK(strstr(pl_plugin_get_error(&registry), "not found") != NULL);
    CHECK(registry.plugin_count == 0);
    int failures = -1;
    CHECK(pl_plugin_poll(&registry, &failures) == 0 && failures == 0);
}

int main(void)
{
    test_order_state_and_lookup();
    test_requirement_failures();
    test_failed_load_unwinds();
    test_missing_library();

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
