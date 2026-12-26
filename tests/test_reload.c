/**
 * @file test_reload.c
 * @brief Checks hot reloading with real shared libraries.
 *
 * Build with -DPETELIB_BUILD_TESTS=ON, then run it through ctest, which passes
 * the folder holding the builds of reload_plugin.c.  Each check copies one of
 * them over the library that is running, as a compiler would.  Exits with 0
 * when every check passes.
 */

#include <stdio.h>
#include <string.h>

#include "check.h"
#include "petelib.h"
#include "reload_plugin.h"

#define MAX_PATH_LENGTH 400
#define RELOAD_TIMEOUT_SECONDS 10.0
#define FILE_TIME_SECONDS 0.05
#define REFUSAL_SECONDS (PLIB_HOT_RELOAD_SETTLE_SECONDS * 3.0)
#define COPY_NAME_START "petelib_reload_live_hot_"
#define DEAD_PROCESS "999999999" /* larger than any process number */

static int checks_run = 0;
static int checks_failed = 0;

static const char *library_folder = "";
static char live_path[MAX_PATH_LENGTH]; /* the library the game "builds" */

static plib_plugin_registry_t registry;

static bool write_file(const char *const path, const void *const bytes, const size_t size)
{
    /* Changes are noticed by the file's time, and Windows may give two quick writes the same one. */
    plib_net_sleep_seconds(FILE_TIME_SECONDS);

    FILE *const file = fopen(path, "wb");

    if (file == NULL)
    {
        return false;
    }

    const bool is_written = fwrite(bytes, 1, size, file) == size;

    return fclose(file) == 0 && is_written;
}

/** @brief "Builds" a variant: copies it over the live library. */
static bool build_variant(const int variant)
{
    char path[MAX_PATH_LENGTH];
    int size = 0;

    snprintf(path, sizeof(path), "%s/petelib_reload_%d%s", library_folder, variant, PLIB_RELOAD_EXTENSION);

    unsigned char *const bytes = LoadFileData(path, &size);

    if (bytes == NULL)
    {
        return false;
    }

    const bool is_written = write_file(live_path, bytes, (size_t)size);

    UnloadFileData(bytes);
    return is_written;
}

/** @brief Polls until something reloads or fails, or the time is up. */
static int poll_for(const double seconds, int *const failures)
{
    const double end = plib_net_time_seconds() + seconds;

    while (plib_net_time_seconds() < end)
    {
        const int reloaded = plib_plugin_poll(&registry, failures);

        if (reloaded > 0 || *failures > 0)
        {
            return reloaded;
        }
    }

    return 0;
}

static const reload_api_t *get_api(void)
{
    return (const reload_api_t *)plib_plugin_get_api(&registry, "reload", 0);
}

/** @brief The number of loaded copies still on disk, debug symbols not included.  Can delete all of them as well. */
static int count_copies(const bool delete_them)
{
    const FilePathList files = LoadDirectoryFiles(library_folder);
    int count = 0;

    for (unsigned int index = 0; index < files.count; ++index)
    {
        const char *const path = files.paths[index];

        if (strncmp(GetFileName(path), COPY_NAME_START, strlen(COPY_NAME_START)) != 0)
        {
            continue;
        }

        count += IsFileExtension(path, PLIB_RELOAD_EXTENSION);

        if (delete_them)
        {
            remove(path);
        }
    }

    UnloadDirectoryFiles(files);
    return count;
}

/** @brief Builds a variant the registry must refuse: the running build has to stay. */
static void check_refused(const int variant, const char *const expected_error)
{
    int failures = 0;

    CHECK(build_variant(variant));
    CHECK(poll_for(RELOAD_TIMEOUT_SECONDS, &failures) == 0);
    CHECK(failures == 1);
    CHECK(strstr(plib_plugin_get_error(&registry), expected_error) != NULL);
    CHECK(get_api() != NULL && get_api()->get_build() == 2);

    /* The same file is not tried again. */
    CHECK(poll_for(REFUSAL_SECONDS, &failures) == 0);
    CHECK(failures == 0);
}

/** @brief A file that can't be loaded at all: reported once, and the old build keeps running. */
static void check_unloadable(const char *const expected_error)
{
    int failures = 0;

    CHECK(poll_for(RELOAD_TIMEOUT_SECONDS, &failures) == 0);
    CHECK(failures == 1);
    CHECK(strstr(plib_plugin_get_error(&registry), expected_error) != NULL);
    CHECK(get_api() != NULL && get_api()->get_build() == 2);

    CHECK(poll_for(REFUSAL_SECONDS, &failures) == 0);
    CHECK(failures == 0);
}

static void test_reload(void)
{
    static const char garbage[] = "this is not a library";
    int unload_count = 0;
    int failures = 0;

    plib_plugin_registry_init(&registry, &unload_count, NULL, 0);

    CHECK(build_variant(1));

    plib_plugin_t *const plugin = plib_plugin_add_library(&registry, live_path, true);

    CHECK(plugin != NULL);

    if (plugin == NULL)
    {
        printf("%s\n", plib_plugin_get_error(&registry));
        return;
    }

    CHECK(plib_plugin_start_all(&registry));
    CHECK(get_api()->get_build() == 1);

    reload_state_t *const state = (reload_state_t *)plugin->context.state;

    CHECK(state->loads == 1);
    CHECK(get_api()->count_up(state) == 1);
    CHECK(get_api()->count_up(state) == 2);

    /* Nothing was rebuilt. */
    CHECK(poll_for(REFUSAL_SECONDS, &failures) == 0 && failures == 0);

    /* A good build replaces the code and keeps the state. */
    CHECK(build_variant(2));
    CHECK(poll_for(RELOAD_TIMEOUT_SECONDS, &failures) == 1 && failures == 0);
    CHECK(get_api()->get_build() == 2);
    CHECK(plugin->context.state == state);
    CHECK(state->loads == 1 && state->reloads == 1);
    CHECK(get_api()->count_up(state) == 3);
    CHECK(count_copies(false) == 1);

    /* Builds that load but don't fit. */
    check_refused(3, "state size");
    check_refused(4, "lower version");
    check_refused(5, "calls itself");
    check_refused(6, "ABI");

    /* Files that don't load. */
    CHECK(build_variant(7));
    check_unloadable("entry point missing");
    CHECK(write_file(live_path, garbage, sizeof(garbage)));
    check_unloadable("could not load library");
    CHECK(remove(live_path) == 0);
    CHECK(poll_for(REFUSAL_SECONDS, &failures) == 0 && failures == 0);
    CHECK(get_api()->count_up(state) == 4);
    CHECK(count_copies(false) == 1);

    /* A failing reload hook is undone: the old build runs, with the state it had. */
    CHECK(build_variant(8));
    CHECK(poll_for(RELOAD_TIMEOUT_SECONDS, &failures) == 0 && failures == 1);
    CHECK(strstr(plib_plugin_get_error(&registry), "failed to reload") != NULL);
    CHECK(get_api()->get_build() == 2);
    CHECK(state->count == 4 && state->reloads == 2);
    CHECK(count_copies(false) == 1);

    /* And a good one still goes in after all that. */
    CHECK(build_variant(2));
    CHECK(poll_for(RELOAD_TIMEOUT_SECONDS, &failures) == 1 && failures == 0);
    CHECK(get_api()->get_build() == 2);
    CHECK(get_api()->count_up(state) == 5);

    CHECK(unload_count == 0);
    plib_plugin_stop_all(&registry);
    CHECK(unload_count == 1);
    CHECK(count_copies(false) == 0);
}

/** @brief Two builds within the same second are still two builds. */
static void test_quick_rebuilds(void)
{
    int unload_count = 0;
    int failures = 0;

    for (int round = 0; round < 3; ++round)
    {
        plib_plugin_registry_init(&registry, &unload_count, NULL, 0);

        CHECK(build_variant(1));
        CHECK(plib_plugin_add_library(&registry, live_path, true) != NULL);
        CHECK(plib_plugin_start_all(&registry));

        /* File times tick every few milliseconds: wait past one tick. */
        CHECK(poll_for(0.05, &failures) == 0);
        CHECK(build_variant(2));
        CHECK(poll_for(RELOAD_TIMEOUT_SECONDS / 5.0, &failures) == 1);

        plib_plugin_stop_all(&registry);
    }

    CHECK(count_copies(false) == 0);
}

/** @brief A copy left behind by a crashed game must not get in the way. */
static void test_leftover_copy(void)
{
    char path[MAX_PATH_LENGTH];
    int unload_count = 0;

    snprintf(path, sizeof(path), "%s/" COPY_NAME_START DEAD_PROCESS "_0%s", library_folder, PLIB_RELOAD_EXTENSION);

    CHECK(write_file(path, "old", 3));

    plib_plugin_registry_init(&registry, &unload_count, NULL, 0);

    CHECK(build_variant(1));
    CHECK(plib_plugin_add_library(&registry, live_path, true) != NULL);
    CHECK(plib_plugin_start_all(&registry));
    plib_plugin_stop_all(&registry);
    CHECK(count_copies(false) == 0);
}

static bool accept_unless_told(const void *const api, void *const user)
{
    return api != NULL && !*(const bool *)user;
}

/** @brief Polls a module until it has dealt with a new file.  @return true if it was swapped in. */
static bool poll_module(plib_hot_module_t *const module, bool *const was_pending)
{
    const double end = plib_net_time_seconds() + RELOAD_TIMEOUT_SECONDS;
    const int load_count = module->load_count;

    *was_pending = false;

    while (module->load_count == load_count && plib_net_time_seconds() < end)
    {
        if (plib_hot_module_poll(module))
        {
            return true;
        }

        *was_pending = *was_pending || module->is_change_pending;
    }

    return false;
}

/** @brief The module on its own, the way game hosts use it. */
static void test_module(void)
{
    static plib_hot_module_t module;
    bool is_refusing = false;
    bool was_pending = false;

    CHECK(build_variant(1));
    CHECK(plib_hot_module_load(&module, live_path, PLIB_PLUGIN_ENTRY_SYMBOL));
    CHECK(module.load_count == 1 && !module.is_change_pending);
    plib_hot_module_set_accept(&module, accept_unless_told, &is_refusing);

    CHECK(build_variant(2));
    CHECK(poll_module(&module, &was_pending) && was_pending);
    CHECK(module.load_count == 2 && !module.is_change_pending);

    const void *const api = module.api;

    /* Refused and broken builds: the count goes up, so a host can tell and go on. */
    is_refusing = true;
    CHECK(build_variant(1));
    CHECK(!poll_module(&module, &was_pending) && was_pending);
    CHECK(module.load_count == 3 && !module.is_change_pending && module.api == api);
    CHECK(strstr(plib_hot_module_get_last_error(), "rejected") != NULL);

    CHECK(write_file(live_path, "broken", 6));
    CHECK(!poll_module(&module, &was_pending) && was_pending);
    CHECK(module.load_count == 4 && !module.is_change_pending && module.api == api);
    CHECK(count_copies(false) == 1);

    plib_hot_module_unload(&module);
    plib_hot_module_unload(&module);
    CHECK(module.api == NULL && count_copies(false) == 0);
}

int main(const int argc, char **const argv)
{
    if (argc < 2)
    {
        printf("usage: petelib_test_reload <folder with the petelib_reload_ libraries>\n");
        return 1;
    }

    SetTraceLogLevel(LOG_WARNING);

    library_folder = argv[1];
    snprintf(live_path, sizeof(live_path), "%s/petelib_reload_live%s", library_folder, PLIB_RELOAD_EXTENSION);

    count_copies(true); /* left by a run that was stopped */

    test_reload();
    test_quick_rebuilds();
    test_leftover_copy();
    test_module();

    remove(live_path);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
