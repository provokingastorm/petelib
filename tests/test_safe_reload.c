/**
 * @file test_safe_reload.c
 * @brief Checks version 2 plugins: refusing, undoing, migrating, and 1,000 reloads in a row.
 *
 * Works like test_reload.c, with the builds of safe_reload_plugin.c.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "petelib.h"
#include "safe_reload_plugin.h"

#define MAX_PATH_LENGTH 400
#define RELOAD_TIMEOUT_SECONDS 10.0
#define STRESS_RELOADS 1000
#define STRESS_REWRITE_SECONDS 0.05 /* file times may tick too slowly to see a change */
#define LIVE_NAME "petelib_safe_live"

static int checks_run = 0;
static int checks_failed = 0;

static const char *library_folder = "";
static char live_path[MAX_PATH_LENGTH];

static plib_plugin_registry_t registry;
static plib_console_t console;
static safe_host_t host;

/* petelib_test_safe_reload can't include windows.h next to raylib.h. */
#if defined(_WIN32)
__declspec(dllimport) void *__stdcall GetCurrentProcess(void);
__declspec(dllimport) int __stdcall GetProcessHandleCount(void *process, unsigned long *count);

/** @brief Open files and other system objects of this program. */
static int count_handles(void)
{
    unsigned long count = 0;

    return GetProcessHandleCount(GetCurrentProcess(), &count) ? (int)count : 0;
}
#else
static int count_handles(void)
{
    const FilePathList files = LoadDirectoryFiles(DirectoryExists("/proc/self/fd") ? "/proc/self/fd" : "/dev/fd");
    const int count = (int)files.count;

    UnloadDirectoryFiles(files);
    return count;
}
#endif

static bool build_variant(const int variant)
{
    char path[MAX_PATH_LENGTH];
    int size = 0;

    snprintf(path, sizeof(path), "%s/petelib_safe_%d%s", library_folder, variant, PLIB_RELOAD_EXTENSION);

    unsigned char *const bytes = LoadFileData(path, &size);
    const bool is_written = bytes != NULL && SaveFileData(live_path, bytes, size);

    UnloadFileData(bytes);
    return is_written;
}

/** @brief Counts (and can delete) the loaded copies with an extension; NULL for all of them. */
static int count_copies(const char *const extension, const bool delete_them)
{
    const FilePathList files = LoadDirectoryFiles(library_folder);
    int count = 0;

    for (unsigned int index = 0; index < files.count; ++index)
    {
        const char *const path = files.paths[index];

        if (strncmp(GetFileName(path), LIVE_NAME "_hot_", strlen(LIVE_NAME "_hot_")) == 0 && (extension == NULL || IsFileExtension(path, extension)))
        {
            count += 1;

            if (delete_them)
            {
                remove(path);
            }
        }
    }

    UnloadDirectoryFiles(files);
    return count;
}

static size_t get_bytes_in_use(void)
{
    plib_core_memory_stats_t stats;

    plib_core_get_memory_stats(&stats, SAFE_PLUGIN_NAME);
    return stats.bytes;
}

static plib_plugin_t *start_variant(const int variant)
{
    memset(&host, 0, sizeof(host));

    host.console = &console;
    host.register_owned = plib_console_register_owned;
    host.unregister_owner = plib_console_unregister_owner;

    plib_console_init(&console);
    plib_plugin_registry_init(&registry, &host, NULL, 0);

    CHECK(build_variant(variant));

    plib_plugin_t *const plugin = plib_plugin_add_library(&registry, live_path, true);

    if (plugin == NULL || !plib_plugin_start_all(&registry))
    {
        printf("could not start: %s\n", plib_plugin_get_error(&registry));
        exit(1);
    }

    plugin->module.settle_seconds = 0.0;
    return plugin;
}

static const safe_api_t *find_safe_api(const uint16_t minor)
{
    return (const safe_api_t *)plib_plugin_find_api(&registry, SAFE_PLUGIN_NAME, 1, minor);
}

/** @brief The build whose code answers the console command; 0 without the command. */
static int run_command(void)
{
    host.command_calls = 0;
    plib_console_execute(&console, "safe_build");
    return host.command_calls;
}

/** @brief Builds a variant that has to be refused, and checks that nothing changed. */
static void check_refused(const int variant, const char *const expected_error)
{
    plib_plugin_t *const plugin = &registry.plugins[0];
    safe_state_t *const state = (safe_state_t *)plugin->context.state;
    const safe_api_t *const api = find_safe_api(0);
    const int running = api->get_build();
    const size_t memory = get_bytes_in_use();

    state->count = 41;

    CHECK(build_variant(variant));
    CHECK(!plib_plugin_reload(&registry, SAFE_PLUGIN_NAME));

    if (strstr(plib_plugin_get_error(&registry), expected_error) == NULL)
    {
        printf("  variant %d: %s\n", variant, plib_plugin_get_error(&registry));
        CHECK(false);
    }

    CHECK(plugin->context.state == state && state->count == 41);
    CHECK(find_safe_api(0) == api && api->get_build() == running);
    CHECK(run_command() == running);
    CHECK(get_bytes_in_use() == memory);
    CHECK(count_copies(PLIB_RELOAD_EXTENSION, false) == 1);
}

static void test_refuse_and_undo(void)
{
    plib_plugin_t *const plugin = start_variant(SAFE_FIRST);
    const safe_api_t *const api = find_safe_api(0);

    CHECK(host.starts == 1 && api->get_build() == SAFE_FIRST && run_command() == SAFE_FIRST);
    CHECK(plib_core_get_api()->find_api(SAFE_PLUGIN_NAME, 1, 0) == api);

    /* Refused before the old code is disturbed. */
    check_refused(SAFE_NEW_LAYOUT, "no migrate hook");
    check_refused(SAFE_SILENT_SIZE, "without a new state version");
    check_refused(SAFE_NEW_REQUIREMENT, "'not_there', which is missing");
    check_refused(SAFE_NEW_MAJOR, "new major version");
    CHECK(host.suspends == 0 && host.resumes == 0);

    /* Undone after it was. */
    check_refused(SAFE_RESUME_FAILS, "resume");
    CHECK(host.suspends == 1 && host.resumes == 2);
    check_refused(SAFE_MIGRATE_FAILS, "migrate");
    CHECK(host.suspends == 2 && host.resumes == 3);
    CHECK(plugin->reload_count == 0);

    /* A good build goes in: same table address, same state. */
    CHECK(build_variant(SAFE_SECOND));
    CHECK(plib_plugin_reload(&registry, SAFE_PLUGIN_NAME));
    CHECK(find_safe_api(0) == api && api->get_build() == SAFE_SECOND);
    CHECK(((safe_state_t *)plugin->context.state)->count == 41);
    CHECK(run_command() == SAFE_SECOND);
    CHECK(plugin->reload_count == 1 && host.starts == 1 && host.stops == 0);

    /* Functions added at the end, still at the same address. */
    CHECK(find_safe_api(1) == NULL);
    CHECK(build_variant(SAFE_MORE_FUNCTIONS));
    CHECK(plib_plugin_reload(&registry, SAFE_PLUGIN_NAME));
    CHECK(find_safe_api(1) == api && api->struct_size == sizeof(*api) && api->get_more() == SAFE_MORE_FUNCTIONS);
    check_refused(SAFE_FIRST, "lower version");

    plib_plugin_update_all(&registry, 0.1f);
    CHECK(host.updates == 1);

    plib_plugin_stop_all(&registry);
    CHECK(host.stops == 1 && run_command() == 0);
    CHECK(get_bytes_in_use() == 0);
    CHECK(plib_core_get_api()->find_api(SAFE_PLUGIN_NAME, 1, 0) == NULL);
    CHECK(count_copies(NULL, false) == 0);
}

static void test_migration(void)
{
    plib_plugin_t *const plugin = start_variant(SAFE_FIRST);

    ((safe_state_t *)plugin->context.state)->count = 1234;

    CHECK(build_variant(SAFE_MIGRATES));
    CHECK(plib_plugin_reload(&registry, SAFE_PLUGIN_NAME));

    const safe_state_v2_t *const state = (const safe_state_v2_t *)plugin->context.state;

    CHECK(plugin->context.state_size == sizeof(*state));
    CHECK((int)state->total == 1234 && state->migrations == 1);

    /* The same version again: nothing to migrate. */
    CHECK(plib_plugin_reload(&registry, SAFE_PLUGIN_NAME));
    CHECK(plugin->context.state == state && state->migrations == 1);

    plib_plugin_stop_all(&registry);
    CHECK(get_bytes_in_use() == 0);
}

/** @brief A plugin that is busy is asked again, and swapped when it is ready. */
static void test_busy(void)
{
    const plib_plugin_t *const plugin = start_variant(SAFE_FIRST);
    int failures = 0;

    host.busy_frames = 3;

    CHECK(build_variant(SAFE_SECOND));
    CHECK(!plib_plugin_reload(&registry, SAFE_PLUGIN_NAME));
    CHECK(plib_plugin_poll(&registry, &failures) == 0 && failures == 0);
    CHECK(plib_plugin_poll(&registry, &failures) == 0 && failures == 0);
    CHECK(find_safe_api(0)->get_build() == SAFE_FIRST && run_command() == SAFE_FIRST);
    CHECK(plib_plugin_poll(&registry, &failures) == 1 && failures == 0);
    CHECK(find_safe_api(0)->get_build() == SAFE_SECOND && plugin->reload_count == 1);

    /* Stopping while a build waits must unload both. */
    host.busy_frames = 1;
    CHECK(!plib_plugin_reload(&registry, SAFE_PLUGIN_NAME));
    CHECK(count_copies(PLIB_RELOAD_EXTENSION, false) == 2);

    plib_plugin_stop_all(&registry);
    CHECK(count_copies(NULL, false) == 0);
    CHECK(get_bytes_in_use() == 0);
}

/** @brief Neither the new nor the old code can resume: out of use until a good build comes. */
static void test_suspended(void)
{
    const plib_plugin_t *const plugin = start_variant(SAFE_FIRST);

    host.refuse_all = true;

    CHECK(!plib_plugin_reload(&registry, SAFE_PLUGIN_NAME));
    CHECK(plugin->is_suspended && find_safe_api(0) == NULL);
    plib_plugin_update_all(&registry, 0.1f);
    CHECK(host.updates == 0);

    host.refuse_all = false;

    CHECK(plib_plugin_reload(&registry, SAFE_PLUGIN_NAME));
    CHECK(!plugin->is_suspended && find_safe_api(0) != NULL && run_command() == SAFE_FIRST);
    CHECK(host.suspends == 1);

    plib_plugin_stop_all(&registry);
    CHECK(get_bytes_in_use() == 0);
}

/** @brief Two registries, one library: each has its own copy, code and state. */
static void test_loaded_twice(void)
{
    static plib_plugin_registry_t second;
    static plib_console_t second_console;
    safe_host_t second_host;
    plib_plugin_t *const plugin = start_variant(SAFE_FIRST);

    second_host = host;
    second_host.console = &second_console;
    plib_console_init(&second_console);
    plib_plugin_registry_init(&second, &second_host, NULL, 0);

    plib_plugin_t *const other = plib_plugin_add_library(&second, live_path, true);

    CHECK(other != NULL && plib_plugin_start_all(&second));

    if (other != NULL)
    {
        CHECK(strcmp(plugin->module.loaded_path, other->module.loaded_path) != 0);
        CHECK(plugin->context.state != other->context.state);
        CHECK(plib_plugin_find_api(&second, SAFE_PLUGIN_NAME, 1, 0) != find_safe_api(0));
    }

    CHECK(build_variant(SAFE_SECOND));
    CHECK(plib_plugin_reload(&registry, SAFE_PLUGIN_NAME));
    CHECK(find_safe_api(0)->get_build() == SAFE_SECOND);

    plib_plugin_stop_all(&second);
    CHECK(find_safe_api(0)->get_build() == SAFE_SECOND);
    CHECK(plib_core_get_api()->find_api(SAFE_PLUGIN_NAME, 1, 0) == find_safe_api(0));
    plib_plugin_stop_all(&registry);
    CHECK(count_copies(NULL, false) == 0);
}

#if defined(PLIB_TEST_HAS_CPP)
static void test_cpp(void)
{
    const plib_plugin_t *const plugin = start_variant(SAFE_CPP);

    CHECK(find_safe_api(0)->get_build() == SAFE_CPP);
    CHECK(build_variant(SAFE_FIRST));
    CHECK(plib_plugin_reload(&registry, SAFE_PLUGIN_NAME) && plugin->reload_count == 1);
    CHECK(build_variant(SAFE_CPP));
    CHECK(plib_plugin_reload(&registry, SAFE_PLUGIN_NAME) && plugin->reload_count == 2);
    plib_plugin_stop_all(&registry);
}
#endif

#if defined(_MSC_VER)
/** @brief The loaded copy has debug symbols of its own, and names them. */
static void test_debug_symbols(void)
{
    const plib_plugin_t *const plugin = start_variant(SAFE_FIRST);
    int size = 0;
    unsigned char *const bytes = LoadFileData(plugin->module.loaded_path, &size);
    const char *const name = TextFormat("%s.pdb", GetFileNameWithoutExt(plugin->module.loaded_path));
    const int length = (int)strlen(name) + 1;
    bool is_named = false;

    for (int offset = 0; bytes != NULL && offset + length <= size && !is_named; ++offset)
    {
        is_named = memcmp(bytes + offset, name, (size_t)length) == 0;
    }

    CHECK(is_named);
    CHECK(count_copies(".pdb", false) == 1);
    UnloadFileData(bytes);

    /* The build's own file is free for the linker, and each reload cleans up. */
    CHECK(plib_plugin_reload(&registry, SAFE_PLUGIN_NAME));
    CHECK(count_copies(".pdb", false) == 1);
    plib_plugin_stop_all(&registry);
    CHECK(count_copies(NULL, false) == 0);
}
#endif

/** @brief 1,000 rebuilds, each noticed and swapped in by plib_plugin_poll. */
static void test_stress(void)
{
    plib_plugin_t *const plugin = start_variant(SAFE_FIRST);
    const safe_api_t *const api = find_safe_api(0);
    const size_t memory = get_bytes_in_use();
    int handles = 0;
    int wrong_builds = 0;
    int all_failures = 0;

    for (int round = 1; round <= STRESS_RELOADS; ++round)
    {
        const int variant = (round % 2 == 1) ? SAFE_SECOND : SAFE_FIRST;
        const double give_up = plib_net_time_seconds() + RELOAD_TIMEOUT_SECONDS;
        double next_write = 0.0;

        while (plugin->reload_count < round && plib_net_time_seconds() < give_up)
        {
            int failures = 0;

            if (plib_net_time_seconds() >= next_write)
            {
                build_variant(variant);
                next_write = plib_net_time_seconds() + STRESS_REWRITE_SECONDS;
            }

            plib_plugin_poll(&registry, &failures);
            all_failures += failures;
        }

        if (plugin->reload_count != round)
        {
            printf("  gave up in round %d: %s\n", round, plib_plugin_get_error(&registry));
            break;
        }

        ((safe_state_t *)plugin->context.state)->count += 1;
        wrong_builds += api->get_build() != variant || run_command() != variant;

        if (round == STRESS_RELOADS / 10)
        {
            handles = count_handles(); /* after the system's own caches are filled */
        }
    }

    CHECK(plugin->reload_count == STRESS_RELOADS);
    CHECK(wrong_builds == 0);
    CHECK(all_failures == 0);
    CHECK(((safe_state_t *)plugin->context.state)->count == STRESS_RELOADS);
    CHECK(host.starts == 1 && host.suspends == STRESS_RELOADS && host.resumes == STRESS_RELOADS);
    CHECK(get_bytes_in_use() == memory);
    CHECK(count_copies(PLIB_RELOAD_EXTENSION, false) == 1);

    const int handles_after = count_handles();

    CHECK(handles_after <= handles + 5);
    printf("%d reloads, open handles %d -> %d\n", plugin->reload_count, handles, handles_after);

    plib_plugin_stop_all(&registry);
    CHECK(get_bytes_in_use() == 0);
    CHECK(count_copies(NULL, false) == 0);
}

int main(const int argc, char **const argv)
{
    if (argc < 2)
    {
        printf("usage: petelib_test_safe_reload <folder with the petelib_safe_ libraries>\n");
        return 1;
    }

    SetTraceLogLevel(LOG_NONE);

    library_folder = argv[1];
    snprintf(live_path, sizeof(live_path), "%s/" LIVE_NAME "%s", library_folder, PLIB_RELOAD_EXTENSION);

    count_copies(NULL, true); /* left by a run that was stopped */

    test_refuse_and_undo();
    test_migration();
    test_busy();
    test_suspended();
    test_loaded_twice();
#if defined(PLIB_TEST_HAS_CPP)
    test_cpp();
#endif
#if defined(_MSC_VER)
    test_debug_symbols();
#endif
    test_stress();

    remove(live_path);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
