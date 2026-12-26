/**
 * @file petelib_hot_reload.c
 * @brief Shared library hot reloading (Windows and POSIX).
 *
 * Deliberately does not include raylib.h: windows.h declares names that
 * clash with raylib's (Rectangle, CloseWindow, DrawText, ...).
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* clock_gettime, stat */
#endif

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE /* st_mtimespec */
#endif

#include <stdio.h>
#include <string.h>

#include "petelib_hot_reload.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/stat.h>
#include <time.h>
#endif

#define PLIB_HOT_RELOAD_ERROR_SIZE 256
#define PLIB_HOT_RELOAD_COPY_CHUNK 65536
#define PLIB_HOT_RELOAD_NO_TIME (-1LL)
#define PLIB_MILLISECONDS_PER_SECOND 1000.0
#define PLIB_NANOSECONDS_PER_SECOND 1000000000LL

static char last_error[PLIB_HOT_RELOAD_ERROR_SIZE] = "";

static void set_error(const char *const message, const char *const detail)
{
    snprintf(last_error, sizeof(last_error), "%s: %s", message, (detail != NULL) ? detail : "");
}

/* ========================================================================== */
/* Platform layer                                                             */
/* ========================================================================== */

#if defined(_WIN32)

static long long get_file_write_time(const char *const path)
{
    WIN32_FILE_ATTRIBUTE_DATA data;

    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &data))
    {
        return PLIB_HOT_RELOAD_NO_TIME;
    }

    return ((long long)data.ftLastWriteTime.dwHighDateTime << 32) | (long long)data.ftLastWriteTime.dwLowDateTime;
}

static double get_time_seconds(void)
{
    return (double)GetTickCount64() / PLIB_MILLISECONDS_PER_SECOND;
}

static void *open_library(const char *const path)
{
    /* A damaged file would otherwise stop the game with a "Bad Image" dialog. */
    DWORD previous_mode = 0;
    const BOOL is_mode_set = SetThreadErrorMode(SEM_FAILCRITICALERRORS, &previous_mode);
    const HMODULE library = LoadLibraryA(path);
    const DWORD load_error = GetLastError();

    if (is_mode_set)
    {
        SetThreadErrorMode(previous_mode, NULL);
    }

    SetLastError(load_error); /* for get_library_error */
    return (void *)library;
}

static void *find_symbol(void *const handle, const char *const name)
{
    /* FARPROC -> void * goes through an integer to keep /W4 quiet. */
    return (void *)(size_t)GetProcAddress((HMODULE)handle, name);
}

static void close_library(void *const handle)
{
    FreeLibrary((HMODULE)handle);
}

static const char *get_library_error(void)
{
    static char message[PLIB_HOT_RELOAD_ERROR_SIZE];
    snprintf(message, sizeof(message), "Windows error %lu", (unsigned long)GetLastError());
    return message;
}

#else

static long long get_file_write_time(const char *const path)
{
    struct stat info;

    if (stat(path, &info) != 0)
    {
        return PLIB_HOT_RELOAD_NO_TIME;
    }

    /* Whole seconds would miss a second build within the same second. */
#if defined(__APPLE__)
    const struct timespec write_time = info.st_mtimespec;
#else
    const struct timespec write_time = info.st_mtim;
#endif

    return (long long)write_time.tv_sec * PLIB_NANOSECONDS_PER_SECOND + (long long)write_time.tv_nsec;
}

static double get_time_seconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec + (double)now.tv_nsec / (double)PLIB_NANOSECONDS_PER_SECOND;
}

static void *open_library(const char *const path)
{
    return dlopen(path, RTLD_NOW | RTLD_LOCAL);
}

static void *find_symbol(void *const handle, const char *const name)
{
    return dlsym(handle, name);
}

static void close_library(void *const handle)
{
    dlclose(handle);
}

static const char *get_library_error(void)
{
    const char *const message = dlerror();
    return (message != NULL) ? message : "unknown dlopen error";
}

#endif

/* ========================================================================== */
/* Helpers                                                                    */
/* ========================================================================== */

/**
 * @brief Copies a file byte for byte.
 *
 * Fails while the linker still holds it.  An old file at `to_path` is deleted
 * rather than overwritten: macOS refuses to run code from a library that was
 * changed in place, and on Linux a program still using it would crash.
 */
static bool copy_file(const char *const from_path, const char *const to_path)
{
    FILE *const source = fopen(from_path, "rb");

    if (source == NULL)
    {
        return false;
    }

    remove(to_path);

    FILE *const destination = fopen(to_path, "wb");

    if (destination == NULL)
    {
        fclose(source);
        return false;
    }

    static unsigned char buffer[PLIB_HOT_RELOAD_COPY_CHUNK];
    bool is_ok = true;
    size_t read_count = 0;

    while ((read_count = fread(buffer, 1, sizeof(buffer), source)) > 0)
    {
        if (fwrite(buffer, 1, read_count, destination) != read_count)
        {
            is_ok = false;
            break;
        }
    }

    if (ferror(source))
    {
        is_ok = false;
    }

    fclose(source);

    if (fclose(destination) != 0)
    {
        is_ok = false;
    }

    if (!is_ok)
    {
        remove(to_path);
    }

    return is_ok;
}

/** @brief Builds the copy's path: "dir/game.dll" + 3 -> "dir/game_hot_3.dll". */
static bool make_copy_path(const char *const source_path, const int copy_number,
                           char *const out_path, const size_t out_size)
{
    const char *const last_slash = strrchr(source_path, '/');
    const char *const last_backslash = strrchr(source_path, '\\');
    const char *const file_name_start = (last_backslash > last_slash) ? last_backslash : last_slash;
    const char *const extension = strrchr(source_path, '.');
    const bool has_extension = extension != NULL && (file_name_start == NULL || extension > file_name_start);
    const size_t stem_length = has_extension ? (size_t)(extension - source_path) : strlen(source_path);

    const int written = snprintf(out_path, out_size, "%.*s_hot_%d%s", (int)stem_length, source_path, copy_number, has_extension ? extension : "");
    return written > 0 && (size_t)written < out_size;
}

/**
 * @brief Copies, loads and resolves the entry point of the current build.
 *
 * On success the module switches to it and the previous build is released.
 */
static bool load_current_build(plib_hot_module_t *const module, const long long write_time)
{
    char copy_path[PLIB_HOT_RELOAD_MAX_PATH];

    if (!make_copy_path(module->source_path, module->load_count, copy_path, sizeof(copy_path)))
    {
        set_error("library path too long", module->source_path);
        return false;
    }

    if (!copy_file(module->source_path, copy_path))
    {
        set_error("could not copy library", copy_path);
        return false;
    }

    void *const handle = open_library(copy_path);

    if (handle == NULL)
    {
        set_error("could not load library", get_library_error());
        remove(copy_path);
        return false;
    }

    const plib_hot_module_entry_fn entry = (plib_hot_module_entry_fn)(size_t)find_symbol(handle, module->entry_symbol);

    const void *const api = (entry != NULL) ? entry() : NULL;

    if (api == NULL)
    {
        set_error("entry point missing or returned NULL", module->entry_symbol);
        close_library(handle);
        remove(copy_path);
        return false;
    }

    if (module->handle != NULL 
        && module->accept != NULL 
        && !module->accept(api, module->accept_user))
    {
        set_error("new build rejected", module->source_path);
        close_library(handle);
        remove(copy_path);

        /* Remember the time so the rejected build is not loaded again. */
        module->loaded_write_time = write_time;
        module->load_count += 1;
        return false;
    }

    /* The new build is good: release the old one. */
    if (module->handle != NULL)
    {
        close_library(module->handle);
        remove(module->loaded_path);
    }

    module->handle = handle;
    module->api = api;
    module->loaded_write_time = write_time;
    module->load_count += 1;

    snprintf(module->loaded_path, sizeof(module->loaded_path), "%s", copy_path);
    return true;
}

/* ========================================================================== */
/* Public API                                                                 */
/* ========================================================================== */

bool plib_hot_module_load(plib_hot_module_t *const module, const char *const library_path,
                        const char *const entry_symbol)
{
    memset(module, 0, sizeof(*module));

    const int path_length = snprintf(module->source_path, sizeof(module->source_path), "%s", library_path);
    const int symbol_length = snprintf(module->entry_symbol, sizeof(module->entry_symbol), "%s", entry_symbol);

    if (path_length <= 0 
        || (size_t)path_length >= sizeof(module->source_path) 
        || symbol_length <= 0 
        || (size_t)symbol_length >= sizeof(module->entry_symbol))
    {
        set_error("library path or entry symbol too long", library_path);
        return false;
    }

    const long long write_time = get_file_write_time(module->source_path);

    if (write_time == PLIB_HOT_RELOAD_NO_TIME)
    {
        set_error("library not found", module->source_path);
        return false;
    }

    return load_current_build(module, write_time);
}

void plib_hot_module_set_accept(plib_hot_module_t *const module, const plib_hot_module_accept_fn accept, void *const user)
{
    module->accept = accept;
    module->accept_user = user;
}

bool plib_hot_module_poll(plib_hot_module_t *const module)
{
    if (module->handle == NULL)
    {
        return false;
    }

    const long long write_time = get_file_write_time(module->source_path);

    if (write_time == PLIB_HOT_RELOAD_NO_TIME || write_time == module->loaded_write_time)
    {
        /* Missing while the linker rewrites it, or unchanged. */
        module->is_change_pending = false;
        return false;
    }

    const double now = get_time_seconds();

    if (!module->is_change_pending || write_time != module->pending_write_time)
    {
        /* New change seen: wait for the file to stop changing. */
        module->is_change_pending = true;
        module->pending_write_time = write_time;
        module->pending_since_seconds = now;
        return false;
    }

    if (now - module->pending_since_seconds < PLIB_HOT_RELOAD_SETTLE_SECONDS)
    {
        return false;
    }

    if (!load_current_build(module, write_time))
    {
        /* Likely still being written; try again after another settle. */
        module->pending_since_seconds = now;
        return false;
    }

    module->is_change_pending = false;
    return true;
}

void plib_hot_module_unload(plib_hot_module_t *const module)
{
    if (module->handle != NULL)
    {
        close_library(module->handle);
        remove(module->loaded_path);
    }

    module->handle = NULL;
    module->api = NULL;
}

const char *plib_hot_module_get_last_error(void)
{
    return last_error;
}
