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
#include <stdlib.h>
#include <string.h>

#include "petelib_hot_reload.h"

#if defined(PETELIB_NO_HOT_RELOAD)

/* Shipped games: nothing here loads code, and everything reports that. */

bool plib_hot_module_load(plib_hot_module_t *const module, const char *const library_path, const char *const entry_symbol)
{
    (void)library_path;
    (void)entry_symbol;

    if (module != NULL)
    {
        memset(module, 0, sizeof(*module));
    }

    return false;
}

void plib_hot_module_set_accept(plib_hot_module_t *const module, const plib_hot_module_accept_fn accept, void *const user)
{
    (void)module;
    (void)accept;
    (void)user;
}

plib_hot_module_check_t plib_hot_module_check(plib_hot_module_t *const module)
{
    (void)module;
    return PLIB_HOT_MODULE_UNCHANGED;
}

plib_hot_module_check_t plib_hot_module_check_now(plib_hot_module_t *const module)
{
    (void)module;
    return PLIB_HOT_MODULE_FAILED;
}

void plib_hot_module_commit(plib_hot_module_t *const module)
{
    (void)module;
}

void plib_hot_module_reject(plib_hot_module_t *const module)
{
    (void)module;
}

bool plib_hot_module_poll(plib_hot_module_t *const module)
{
    (void)module;
    return false;
}

void plib_hot_module_unload(plib_hot_module_t *const module)
{
    (void)module;
}

const char *plib_hot_module_get_last_error(void)
{
    return "petelib was built without hot reload (PETELIB_HOT_RELOAD is OFF)";
}

#else

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#include <windows.h>
#else
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <signal.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif

#define PLIB_HOT_RELOAD_ERROR_SIZE (PLIB_HOT_RELOAD_MAX_PATH + 128) /**< a message and a path */
#define PLIB_HOT_RELOAD_COPY_MARK "_hot_"   /**< in the name of every copy */
#define PLIB_HOT_RELOAD_MAX_NAME_TRIES 1000 /**< copy names to try before giving up */
#define PLIB_HOT_RELOAD_MAX_ATTEMPTS 3      /**< loads of one file before it counts as broken */
#define PLIB_HOT_RELOAD_NO_TIME (-1LL)
#define PLIB_MILLISECONDS_PER_SECOND 1000.0
#define PLIB_NANOSECONDS_PER_SECOND 1000000000LL

static char last_error[PLIB_HOT_RELOAD_ERROR_SIZE] = "";
static int next_copy_number = 0; /* shared by every module, so two never pick the same name */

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

static unsigned long get_process_id(void)
{
    return (unsigned long)GetCurrentProcessId();
}

static bool is_process_running(const unsigned long process_id)
{
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)process_id);
    DWORD exit_code = 0;

    if (process == NULL)
    {
        return GetLastError() == ERROR_ACCESS_DENIED; /* it exists, but isn't ours */
    }

    const bool is_running = GetExitCodeProcess(process, &exit_code) && exit_code == STILL_ACTIVE;

    CloseHandle(process);
    return is_running;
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

static unsigned long get_process_id(void)
{
    return (unsigned long)getpid();
}

static bool is_process_running(const unsigned long process_id)
{
    return kill((pid_t)process_id, 0) == 0 || errno == EPERM;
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

/** @brief Reads a whole file.  Fails while the linker still holds it.  Release with free. */
static unsigned char *read_file(const char *const path, size_t *const out_size)
{
    FILE *const file = fopen(path, "rb");

    if (file == NULL)
    {
        return NULL;
    }

    unsigned char *bytes = NULL;
    const long size = (fseek(file, 0, SEEK_END) == 0) ? ftell(file) : -1;

    if (size > 0 && fseek(file, 0, SEEK_SET) == 0)
    {
        bytes = (unsigned char *)malloc((size_t)size);

        if (bytes != NULL && fread(bytes, 1, (size_t)size, file) != (size_t)size)
        {
            free(bytes);
            bytes = NULL;
        }
    }

    fclose(file);

    *out_size = (bytes != NULL) ? (size_t)size : 0;
    return bytes;
}

/**
 * @brief Writes a file that must not exist yet.
 *
 * Never overwriting matters: another program may be running the old one, and
 * macOS refuses to run code from a library that was changed in place.
 */
static bool write_new_file(const char *const path, const unsigned char *const bytes, const size_t size)
{
    FILE *const file = fopen(path, "wbx");

    if (file == NULL)
    {
        return false;
    }

    const bool is_written = fwrite(bytes, 1, size, file) == size;

    if (fclose(file) != 0 || !is_written)
    {
        remove(path);
        return false;
    }

    return true;
}

static bool file_exists(const char *const path)
{
    return get_file_write_time(path) != PLIB_HOT_RELOAD_NO_TIME;
}

/** @brief The part of a path after the last slash. */
static const char *get_file_name(const char *const path)
{
    const char *const last_slash = strrchr(path, '/');
    const char *const last_backslash = strrchr(path, '\\');
    const char *const separator = (last_backslash > last_slash) ? last_backslash : last_slash;

    return (separator != NULL) ? separator + 1 : path;
}

/** @brief Where the extension starts, dot included; the end of the path without one. */
static size_t get_stem_length(const char *const path)
{
    const char *const extension = strrchr(get_file_name(path), '.');

    return (extension != NULL) ? (size_t)(extension - path) : strlen(path);
}

/**
 * @brief Finds a free name: "dir/game.dll" -> "dir/game_hot_4711_3.dll".
 *
 * The process number keeps programs apart that run from the same folder, and
 * the counter keeps apart the modules of one program.
 */
static bool make_copy_path(const char *const source_path, char *const out_path, const size_t out_size)
{
    const size_t stem_length = get_stem_length(source_path);

    for (int attempt = 0; attempt < PLIB_HOT_RELOAD_MAX_NAME_TRIES; ++attempt)
    {
        const int written = snprintf(out_path, out_size, "%.*s" PLIB_HOT_RELOAD_COPY_MARK "%lu_%d%s", (int)stem_length, source_path, get_process_id(), next_copy_number, source_path + stem_length);

        if (written <= 0 || (size_t)written >= out_size)
        {
            return false;
        }

        next_copy_number += 1;

        if (!file_exists(out_path))
        {
            return true;
        }
    }

    return false;
}

/** @brief The debug symbols that belong to a copy: the same name, ending in .pdb. */
static bool make_symbols_path(const char *const copy_path, char *const out_path, const size_t out_size)
{
    const int written = snprintf(out_path, out_size, "%.*s.pdb", (int)get_stem_length(copy_path), copy_path);

    return written > 0 && (size_t)written < out_size;
}

static void remove_copy(const char *const copy_path)
{
    char symbols_path[PLIB_HOT_RELOAD_MAX_PATH];

    remove(copy_path);

    if (make_symbols_path(copy_path, symbols_path, sizeof(symbols_path)))
    {
        remove(symbols_path);
    }
}

/** @brief Deletes a file if it is a copy made by a program that no longer runs. */
static void remove_if_stale(const char *const source_path, const char *const file_name)
{
    const char *const source_name = get_file_name(source_path);
    const size_t folder_length = (size_t)(source_name - source_path);
    const size_t stem_length = get_stem_length(source_path) - folder_length;
    const size_t mark_length = strlen(PLIB_HOT_RELOAD_COPY_MARK);
    char path[PLIB_HOT_RELOAD_MAX_PATH];

    if (strncmp(file_name, source_name, stem_length) != 0 || strncmp(file_name + stem_length, PLIB_HOT_RELOAD_COPY_MARK, mark_length) != 0)
    {
        return;
    }

    const char *const number = file_name + stem_length + mark_length;
    char *number_end = NULL;
    const unsigned long process_id = strtoul(number, &number_end, 10);

    if (number_end == number || *number_end != '_' || process_id == 0 || is_process_running(process_id))
    {
        return;
    }

    const int written = snprintf(path, sizeof(path), "%.*s%s", (int)folder_length, source_path, file_name);

    if (written > 0 && (size_t)written < sizeof(path))
    {
        remove(path);
    }
}

/** @brief Cleans up after programs that crashed or were stopped. */
static void remove_stale_copies(const char *const source_path)
{
    const int folder_length = (int)(get_file_name(source_path) - source_path);
    char folder[PLIB_HOT_RELOAD_MAX_PATH + 4];

#if defined(_WIN32)
    WIN32_FIND_DATAA found;

    snprintf(folder, sizeof(folder), "%.*s*", folder_length, source_path);

    const HANDLE search = FindFirstFileA(folder, &found);

    if (search == INVALID_HANDLE_VALUE)
    {
        return;
    }

    do
    {
        remove_if_stale(source_path, found.cFileName);
    } while (FindNextFileA(search, &found));

    FindClose(search);
#else
    snprintf(folder, sizeof(folder), "%.*s.", folder_length, source_path);

    DIR *const search = opendir(folder);

    if (search == NULL)
    {
        return;
    }

    for (const struct dirent *found = readdir(search); found != NULL; found = readdir(search))
    {
        remove_if_stale(source_path, found->d_name);
    }

    closedir(search);
#endif
}

/* ========================================================================== */
/* Debug symbols                                                              */
/* ========================================================================== */

#if defined(_WIN32)

#define PE_DEBUG_DIRECTORY 6
#define PE_DEBUG_ENTRY_SIZE 28
#define PE_DEBUG_CODEVIEW 2
#define PE_SECTION_SIZE 40
#define PE_RSDS_PATH_OFFSET 24 /**< after "RSDS", a GUID and the age */

/** @brief Reads a little endian number, or 0 past the end of the file. */
static size_t read_number(const unsigned char *const image, const size_t size, const size_t offset, const size_t byte_count)
{
    size_t value = 0;

    if (offset > size || size - offset < byte_count)
    {
        return 0;
    }

    for (size_t index = 0; index < byte_count; ++index)
    {
        value |= (size_t)image[offset + index] << (8 * index);
    }

    return value;
}

/**
 * @brief Finds the path of the .pdb file that is stored in a DLL.
 * @param[out] out_capacity Bytes there, the terminator included.
 * @return The path, or NULL when the DLL has no debug symbols.
 */
static char *find_symbols_path(unsigned char *const image, const size_t size, size_t *const out_capacity)
{
    const size_t header = read_number(image, size, 0x3C, 4);

    if (header > size || size - header < 24 || memcmp(image + header, "PE\0\0", 4) != 0)
    {
        return NULL;
    }

    const size_t section_count = read_number(image, size, header + 6, 2);
    const size_t optional = header + 24;
    const size_t sections = optional + read_number(image, size, header + 20, 2);
    const bool is_64_bit = read_number(image, size, optional, 2) == 0x20B;
    const size_t directory = optional + (is_64_bit ? 112 : 96) + PE_DEBUG_DIRECTORY * 8;
    const size_t address = read_number(image, size, directory, 4);
    const size_t entry_count = read_number(image, size, directory + 4, 4) / PE_DEBUG_ENTRY_SIZE;
    size_t entries = 0;

    for (size_t index = 0; index < section_count; ++index)
    {
        const size_t section = sections + index * PE_SECTION_SIZE;
        const size_t section_address = read_number(image, size, section + 12, 4);
        const size_t section_size = read_number(image, size, section + 16, 4);

        if (address >= section_address && address - section_address < section_size)
        {
            entries = read_number(image, size, section + 20, 4) + (address - section_address);
            break;
        }
    }

    for (size_t index = 0; address != 0 && entries != 0 && index < entry_count && entries + index * PE_DEBUG_ENTRY_SIZE < size; ++index)
    {
        const size_t entry = entries + index * PE_DEBUG_ENTRY_SIZE;
        const size_t data_size = read_number(image, size, entry + 16, 4);
        const size_t data = read_number(image, size, entry + 24, 4);

        if (read_number(image, size, entry + 12, 4) != PE_DEBUG_CODEVIEW || data_size <= PE_RSDS_PATH_OFFSET || data > size || size - data < data_size)
        {
            continue;
        }

        char *const path = (char *)image + data + PE_RSDS_PATH_OFFSET;
        const size_t capacity = data_size - PE_RSDS_PATH_OFFSET;

        if (memcmp(image + data, "RSDS", 4) == 0 && memchr(path, '\0', capacity) != NULL)
        {
            *out_capacity = capacity;
            return path;
        }
    }

    return NULL;
}

/**
 * @brief Gives a copied DLL its own copy of the debug symbols.
 *
 * A debugger keeps the .pdb file open, even after the DLL is unloaded, and that
 * would stop the next build from writing it.  When anything is missing the copy
 * just keeps using the original symbols.
 */
static void separate_symbols(unsigned char *const image, const size_t size, const char *const source_path, const char *const copy_path)
{
    char copy_symbols[PLIB_HOT_RELOAD_MAX_PATH];
    char beside_source[PLIB_HOT_RELOAD_MAX_PATH];
    size_t capacity = 0;
    size_t symbols_size = 0;
    char *const stored_path = find_symbols_path(image, size, &capacity);

    if (stored_path == NULL || !make_symbols_path(copy_path, copy_symbols, sizeof(copy_symbols)))
    {
        return;
    }

    /* Only the name: a debugger also looks in the DLL's own folder. */
    const char *const new_name = get_file_name(copy_symbols);

    if (strlen(new_name) >= capacity)
    {
        return;
    }

    unsigned char *symbols = read_file(stored_path, &symbols_size);

    if (symbols == NULL)
    {
        snprintf(beside_source, sizeof(beside_source), "%.*s%s", (int)(get_file_name(source_path) - source_path), source_path, get_file_name(stored_path));
        symbols = read_file(beside_source, &symbols_size);
    }

    if (symbols != NULL && write_new_file(copy_symbols, symbols, symbols_size))
    {
        memset(stored_path, 0, capacity);
        memcpy(stored_path, new_name, strlen(new_name));
    }

    free(symbols);
}

#endif

/* ========================================================================== */
/* Loading                                                                    */
/* ========================================================================== */

typedef enum load_result_e
{
    LOAD_OK = 0,
    LOAD_UNREADABLE, /**< the file can't be read or copied now, but that may pass */
    LOAD_BROKEN      /**< the file was read, and isn't a usable library */
} load_result_t;

/** @brief Copies and loads the current file as the module's next build. */
static load_result_t load_next(plib_hot_module_t *const module, const long long write_time)
{
    size_t size = 0;
    unsigned char *const image = read_file(module->source_path, &size);

    if (image == NULL)
    {
        set_error("could not read library", module->source_path);
        return LOAD_UNREADABLE;
    }

    if (!make_copy_path(module->source_path, module->next_path, sizeof(module->next_path)))
    {
        free(image);
        set_error("no free name for the copy, or its path is too long", module->source_path);
        return LOAD_UNREADABLE;
    }

#if defined(_WIN32)
    separate_symbols(image, size, module->source_path, module->next_path);
#endif

    const bool is_copied = write_new_file(module->next_path, image, size);

    free(image);

    if (!is_copied)
    {
        set_error("could not copy library", module->next_path);
        remove_copy(module->next_path);
        return LOAD_UNREADABLE;
    }

    void *const handle = open_library(module->next_path);

    if (handle == NULL)
    {
        set_error("could not load library", get_library_error());
        remove_copy(module->next_path);
        return LOAD_BROKEN;
    }

    const plib_hot_module_entry_fn entry = (plib_hot_module_entry_fn)(size_t)find_symbol(handle, module->entry_symbol);
    const void *const api = (entry != NULL) ? entry() : NULL;

    if (api == NULL)
    {
        set_error("entry point missing or returned NULL", module->entry_symbol);
        close_library(handle);
        remove_copy(module->next_path);
        return LOAD_BROKEN;
    }

    module->next_handle = handle;
    module->next_api = api;
    module->next_write_time = write_time;
    return LOAD_OK;
}

/** @brief Marks the current file as dealt with, so only a newer one is looked at. */
static void finish_change(plib_hot_module_t *const module, const long long write_time)
{
    module->loaded_write_time = write_time;
    module->is_change_pending = false;
    module->failed_attempts = 0;
    module->load_count += 1;
}

/** @brief Unloads the next build, if there is one. */
static void drop_next(plib_hot_module_t *const module)
{
    if (module->next_handle != NULL)
    {
        close_library(module->next_handle);
        remove_copy(module->next_path);
    }

    module->next_handle = NULL;
    module->next_api = NULL;
}

/* ========================================================================== */
/* Public API                                                                 */
/* ========================================================================== */

bool plib_hot_module_load(plib_hot_module_t *const module, const char *const library_path,
                        const char *const entry_symbol)
{
    memset(module, 0, sizeof(*module));

    module->settle_seconds = PLIB_HOT_RELOAD_SETTLE_SECONDS;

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

    remove_stale_copies(module->source_path);

    if (load_next(module, write_time) != LOAD_OK)
    {
        return false;
    }

    plib_hot_module_commit(module);
    return true;
}

void plib_hot_module_set_accept(plib_hot_module_t *const module, const plib_hot_module_accept_fn accept, void *const user)
{
    module->accept = accept;
    module->accept_user = user;
}

plib_hot_module_check_t plib_hot_module_check(plib_hot_module_t *const module)
{
    if (module->handle == NULL)
    {
        return PLIB_HOT_MODULE_UNCHANGED;
    }

    if (module->next_handle != NULL)
    {
        return PLIB_HOT_MODULE_READY;
    }

    const long long write_time = get_file_write_time(module->source_path);

    if (write_time == PLIB_HOT_RELOAD_NO_TIME || write_time == module->loaded_write_time)
    {
        /* Missing while the linker rewrites it, or unchanged. */
        module->is_change_pending = false;
        return PLIB_HOT_MODULE_UNCHANGED;
    }

    const double now = get_time_seconds();

    if (!module->is_change_pending || write_time != module->pending_write_time)
    {
        /* New change seen: wait for the file to stop changing. */
        module->is_change_pending = true;
        module->pending_write_time = write_time;
        module->pending_since_seconds = now;
        module->failed_attempts = 0;
        return PLIB_HOT_MODULE_UNCHANGED;
    }

    if (now - module->pending_since_seconds < module->settle_seconds)
    {
        return PLIB_HOT_MODULE_UNCHANGED;
    }

    const load_result_t result = load_next(module, write_time);

    if (result == LOAD_OK)
    {
        return PLIB_HOT_MODULE_READY;
    }

    /* Maybe still being written: try again after another settle, but not
     * forever, and say so. */
    module->pending_since_seconds = now;
    module->failed_attempts += 1;

    if (module->failed_attempts < PLIB_HOT_RELOAD_MAX_ATTEMPTS)
    {
        return PLIB_HOT_MODULE_UNCHANGED;
    }

    if (result == LOAD_BROKEN)
    {
        finish_change(module, write_time);
        return PLIB_HOT_MODULE_FAILED;
    }

    /* A locked file can become readable without changing: report once, go on trying. */
    return (module->failed_attempts == PLIB_HOT_RELOAD_MAX_ATTEMPTS) ? PLIB_HOT_MODULE_FAILED : PLIB_HOT_MODULE_UNCHANGED;
}

plib_hot_module_check_t plib_hot_module_check_now(plib_hot_module_t *const module)
{
    if (module->handle == NULL)
    {
        set_error("nothing is loaded", module->source_path);
        return PLIB_HOT_MODULE_FAILED;
    }

    if (module->next_handle != NULL)
    {
        return PLIB_HOT_MODULE_READY;
    }

    const long long write_time = get_file_write_time(module->source_path);

    return (load_next(module, write_time) == LOAD_OK) ? PLIB_HOT_MODULE_READY : PLIB_HOT_MODULE_FAILED;
}

void plib_hot_module_commit(plib_hot_module_t *const module)
{
    if (module->next_handle == NULL)
    {
        return;
    }

    if (module->handle != NULL)
    {
        close_library(module->handle);
        remove_copy(module->loaded_path);
    }

    module->handle = module->next_handle;
    module->api = module->next_api;
    module->next_handle = NULL;
    module->next_api = NULL;

    snprintf(module->loaded_path, sizeof(module->loaded_path), "%s", module->next_path);
    finish_change(module, module->next_write_time);
}

void plib_hot_module_reject(plib_hot_module_t *const module)
{
    if (module->next_handle != NULL)
    {
        drop_next(module);
        finish_change(module, module->next_write_time);
    }
}

bool plib_hot_module_poll(plib_hot_module_t *const module)
{
    if (plib_hot_module_check(module) != PLIB_HOT_MODULE_READY)
    {
        return false;
    }

    if (module->accept != NULL && !module->accept(module->next_api, module->accept_user))
    {
        set_error("new build rejected", module->source_path);
        plib_hot_module_reject(module);
        return false;
    }

    plib_hot_module_commit(module);
    return true;
}

void plib_hot_module_unload(plib_hot_module_t *const module)
{
    drop_next(module);

    if (module->handle != NULL)
    {
        close_library(module->handle);
        remove_copy(module->loaded_path);
    }

    module->handle = NULL;
    module->api = NULL;
}

const char *plib_hot_module_get_last_error(void)
{
    return last_error;
}

#endif /* PETELIB_NO_HOT_RELOAD */
