/**
 * @file test_crash.c
 * @brief Crashes copies of itself and reads the reports.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "petelib_crash_api.h"
#include "petelib_version.h"
#include "petelib_os.h"
#include "raylib.h"

#if defined(_MSC_VER)
#include <crtdbg.h>
#endif

#include "check.h"

static int checks_run = 0;
static int checks_failed = 0;

static size_t get_blocks(void)
{
    plib_core_memory_stats_t stats;

    plib_core_get_memory_stats(&stats, NULL);
    return stats.blocks;
}

#define FOLDER "petelib_crash_files" /* not the name of this program */

/* The address sanitizer on Windows looks at bad memory accesses first and ends the program. */
#if defined(_MSC_VER) && defined(__SANITIZE_ADDRESS__)
#define CAN_TEST_BAD_ACCESS 0
#else
#define CAN_TEST_BAD_ACCESS 1
#endif

static const plib_crash_api_t *crash = NULL;

static bool install(void)
{
    const plib_crash_config_t config = { .struct_size = sizeof(config), .folder = FOLDER, .application = "Crash test", .version = "1.2.3" };

    return crash->install(plib_core_get_api(), &config) == PLIB_OK;
}

/** @brief The copy that crashes. */
static int run_crash(const char *const how)
{
    volatile uintptr_t bad_address = 64; /* not 0, which the sanitizers catch before it crashes */

#if defined(_MSC_VER)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT); /* no dialogs */
#endif

    if (!install())
    {
        return 0;
    }

    plib_core_get_api()->log(PLIB_LOG_INFO, "test", "about to crash");
    crash->set_note("level 3, boss fight");

    if (strcmp(how, "abort") == 0)
    {
        abort();
    }

    *(volatile int *)bad_address = 1;
    return 0;
}

static void clear_folder(void)
{
    const FilePathList files = LoadDirectoryFiles(FOLDER);

    for (unsigned int index = 0; index < files.count; ++index)
    {
        plib_os_remove_file(files.paths[index]);
    }

    UnloadDirectoryFiles(files);
}

/** @brief Runs this program again to crash, and checks the report it leaves. */
static void test_crash(const char *const program, const char *const how, const char *const reason)
{
    char command[1024];
    int reports = 0;

    clear_folder();

#if defined(_WIN32)
    snprintf(command, sizeof(command), "\"\"%s\" %s 2>nul\"", program, how);
#else
    snprintf(command, sizeof(command), "\"%s\" %s 2>/dev/null", program, how);
#endif

    CHECK(system(command) != 0);

    const FilePathList files = LoadDirectoryFiles(FOLDER);

    for (unsigned int index = 0; index < files.count; ++index)
    {
        if (!IsFileExtension(files.paths[index], ".txt"))
        {
            continue;
        }

        char *const text = LoadFileText(files.paths[index]);

        reports += 1;
        CHECK(strstr(text, "Application: Crash test\nVersion: 1.2.3\n") != NULL);
        CHECK(strstr(text, reason) != NULL);
        CHECK(strstr(text, "Note: level 3, boss fight\n") != NULL && strstr(text, "INFO: test: about to crash") != NULL);
#if defined(_WIN32) || defined(__GLIBC__) || defined(__APPLE__)
        CHECK(strstr(text, "petelib: " PLIB_VERSION_TEXT "\n") != NULL);
        CHECK(strstr(text, "petelib_test_crash") != NULL); /* the stack names the program */
#endif
        UnloadFileText(text);
    }

    CHECK(reports == 1);
#if defined(_WIN32)
    CHECK(files.count == 2); /* and a .dmp */
#endif
    UnloadDirectoryFiles(files);
}

static void test_report(void)
{
    char path[256];
    char tiny[4];

    CHECK(crash->write_report("too early", path, sizeof(path)) == PLIB_ERROR_INVALID_ARGUMENT && path[0] == '\0');
    CHECK(install() && install());
    CHECK(crash->write_report("the level is broken", path, sizeof(path)) == PLIB_OK);

    char *const text = LoadFileText(path);

    CHECK(text != NULL && strstr(text, "Reason: the level is broken\n") != NULL);
    UnloadFileText(text);
    CHECK(crash->write_report("again", tiny, sizeof(tiny)) == PLIB_ERROR_CAPACITY);

    /* More than fits is cut, not written past the end. */
    char *const long_reason = (char *)malloc(60000);

    memset(long_reason, 'x', 59999);
    long_reason[59999] = '\0';
    CHECK(crash->write_report(long_reason, NULL, 0) == PLIB_OK);
    crash->set_note(long_reason);
    free(long_reason);
    crash->uninstall();
    crash->uninstall();
}

static void test_recent_log(void)
{
    const plib_core_api_t *const core = plib_core_get_api();
    char number[8];

    CHECK(plib_core_get_recent_log(-1) == NULL && plib_core_get_recent_log(32) == NULL);

    for (int index = 0; index < 40; ++index)
    {
        snprintf(number, sizeof(number), "%d", index);
        core->log(PLIB_LOG_DEBUG, "test", number);
    }

    CHECK(strcmp(plib_core_get_recent_log(0), "DEBUG: test: 39") == 0 && strcmp(plib_core_get_recent_log(31), "DEBUG: test: 8") == 0);
}

int main(const int argc, char **const argv)
{
    crash = plib_crash_get_api();

    if (argc > 1)
    {
        return run_crash(argv[1]);
    }

    SetTraceLogLevel(LOG_NONE);
    test_report();
    test_recent_log();
    test_crash(argv[0], "abort", "abort");

#if CAN_TEST_BAD_ACCESS
#if defined(_WIN32)
    test_crash(argv[0], "access", "Reason: exception 0xc0000005\n");
#else
    test_crash(argv[0], "access", "Reason: SIGSEGV");
#endif
#endif

    clear_folder();

    CHECK(get_blocks() == 0);
    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
