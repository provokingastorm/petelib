/**
 * @file petelib_os.c
 * @brief Threads and files on Windows and POSIX (see petelib_os.h).
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* fsync, sysconf, stat */
#endif

#if defined(__APPLE__)
#define _DARWIN_C_SOURCE /* st_mtimespec, _SC_NPROCESSORS_ONLN */
#elif !defined(_WIN32)
#define _DEFAULT_SOURCE /* _SC_NPROCESSORS_ONLN */
#endif

#include "petelib_os.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define NANOSECONDS_PER_SECOND 1000000000LL

/** @brief Fails to compile when a system object does not fit in its box. */
#define CHECK_FITS(box, type) typedef char type##_fits[(sizeof(type) <= sizeof(((box *)0)->storage)) ? 1 : -1]

#if defined(_WIN32)

/* ========================================================================== */
/* Windows: threads                                                           */
/* ========================================================================== */

CHECK_FITS(plib_os_mutex_t, SRWLOCK);
CHECK_FITS(plib_os_condition_t, CONDITION_VARIABLE);

void plib_os_mutex_init(plib_os_mutex_t *const mutex)
{
    InitializeSRWLock((SRWLOCK *)(void *)mutex->storage);
}

void plib_os_mutex_destroy(plib_os_mutex_t *const mutex)
{
    (void)mutex;
}

void plib_os_mutex_lock(plib_os_mutex_t *const mutex)
{
    AcquireSRWLockExclusive((SRWLOCK *)(void *)mutex->storage);
}

void plib_os_mutex_unlock(plib_os_mutex_t *const mutex)
{
    ReleaseSRWLockExclusive((SRWLOCK *)(void *)mutex->storage);
}

void plib_os_condition_init(plib_os_condition_t *const condition)
{
    InitializeConditionVariable((CONDITION_VARIABLE *)(void *)condition->storage);
}

void plib_os_condition_destroy(plib_os_condition_t *const condition)
{
    (void)condition;
}

void plib_os_condition_wait(plib_os_condition_t *const condition, plib_os_mutex_t *const mutex)
{
    SleepConditionVariableSRW((CONDITION_VARIABLE *)(void *)condition->storage, (SRWLOCK *)(void *)mutex->storage, INFINITE, 0);
}

void plib_os_condition_wake_all(plib_os_condition_t *const condition)
{
    WakeAllConditionVariable((CONDITION_VARIABLE *)(void *)condition->storage);
}

static DWORD WINAPI run_thread(void *const argument)
{
    const plib_os_thread_t *const thread = (const plib_os_thread_t *)argument;

    thread->run(thread->user);
    return 0;
}

bool plib_os_thread_start(plib_os_thread_t *const thread, void (*const run)(void *user), void *const user)
{
    thread->run = run;
    thread->user = user;
    thread->storage[0] = CreateThread(NULL, 0, run_thread, thread, 0, NULL);
    return thread->storage[0] != NULL;
}

void plib_os_thread_join(plib_os_thread_t *const thread)
{
    WaitForSingleObject(thread->storage[0], INFINITE);
    CloseHandle(thread->storage[0]);
}

int32_t plib_os_get_processor_count(void)
{
    SYSTEM_INFO info;

    GetSystemInfo(&info);
    return (int32_t)info.dwNumberOfProcessors;
}

uint64_t plib_os_get_thread_id(void)
{
    return (uint64_t)GetCurrentThreadId();
}

/* ========================================================================== */
/* Windows: files                                                             */
/* ========================================================================== */

static bool to_wide(const char *const path, wchar_t *const out_path)
{
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, out_path, PLIB_OS_MAX_PATH) > 0;
}

plib_result_t plib_os_read_file(const plib_core_api_t *const core, const char *const owner, const char *const path, const size_t max_size, void **const out_data, size_t *const out_size)
{
    wchar_t wide[PLIB_OS_MAX_PATH];
    LARGE_INTEGER length;
    DWORD read = 0;

    *out_data = NULL;
    *out_size = 0;

    if (!to_wide(path, wide))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const HANDLE file = CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

    if (file == INVALID_HANDLE_VALUE)
    {
        const DWORD error = GetLastError();

        return (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) ? PLIB_ERROR_NOT_FOUND : PLIB_ERROR_PLATFORM;
    }

    plib_result_t result = GetFileSizeEx(file, &length) ? PLIB_OK : PLIB_ERROR_PLATFORM;

    if (result == PLIB_OK && ((unsigned long long)length.QuadPart > max_size || length.QuadPart >= MAXDWORD))
    {
        result = PLIB_ERROR_CAPACITY;
    }

    if (result == PLIB_OK)
    {
        const size_t size = (size_t)length.QuadPart;
        unsigned char *const data = (unsigned char *)core->allocate(size + 1, 0, owner);

        if (data == NULL)
        {
            result = PLIB_ERROR_OUT_OF_MEMORY;
        }
        else if (!ReadFile(file, data, (DWORD)size, &read, NULL) || read != size)
        {
            core->release(data);
            result = PLIB_ERROR_PLATFORM;
        }
        else
        {
            data[size] = 0;
            *out_data = data;
            *out_size = size;
        }
    }

    CloseHandle(file);
    return result;
}

plib_result_t plib_os_write_file(const char *const path, const void *const data, const size_t size)
{
    wchar_t wide[PLIB_OS_MAX_PATH];
    DWORD written = 0;

    if (!to_wide(path, wide) || size >= MAXDWORD)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const HANDLE file = CreateFileW(wide, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

    if (file == INVALID_HANDLE_VALUE)
    {
        return PLIB_ERROR_PLATFORM;
    }

    const bool is_written = WriteFile(file, data, (DWORD)size, &written, NULL) && written == size && FlushFileBuffers(file);

    return (CloseHandle(file) && is_written) ? PLIB_OK : PLIB_ERROR_PLATFORM;
}

bool plib_os_replace_file(const char *const from, const char *const to)
{
    wchar_t wide_from[PLIB_OS_MAX_PATH];
    wchar_t wide_to[PLIB_OS_MAX_PATH];

    return to_wide(from, wide_from) && to_wide(to, wide_to) && MoveFileExW(wide_from, wide_to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

bool plib_os_remove_file(const char *const path)
{
    wchar_t wide[PLIB_OS_MAX_PATH];

    return to_wide(path, wide) && DeleteFileW(wide);
}

plib_os_stamp_t plib_os_get_stamp(const char *const path)
{
    wchar_t wide[PLIB_OS_MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA info;
    plib_os_stamp_t stamp = { PLIB_OS_NO_TIME, 0 };

    if (to_wide(path, wide) && GetFileAttributesExW(wide, GetFileExInfoStandard, &info))
    {
        stamp.write_time = ((int64_t)info.ftLastWriteTime.dwHighDateTime << 32) | (int64_t)info.ftLastWriteTime.dwLowDateTime;
        stamp.size = ((int64_t)info.nFileSizeHigh << 32) | (int64_t)info.nFileSizeLow;
    }

    return stamp;
}

static bool make_one_folder(const char *const path)
{
    wchar_t wide[PLIB_OS_MAX_PATH];

    if (!to_wide(path, wide))
    {
        return false;
    }

    if (CreateDirectoryW(wide, NULL))
    {
        return true;
    }

    const DWORD attributes = GetFileAttributesW(wide);

    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool plib_os_get_data_folder(char *const out_path, const size_t capacity)
{
    wchar_t wide[PLIB_OS_MAX_PATH];
    const DWORD length = GetEnvironmentVariableW(L"APPDATA", wide, PLIB_OS_MAX_PATH);

    return length > 0 && length < PLIB_OS_MAX_PATH && WideCharToMultiByte(CP_UTF8, 0, wide, -1, out_path, (int)capacity, NULL, NULL) > 0;
}

bool plib_os_get_language(char *const out_language, const size_t capacity)
{
    wchar_t wide[LOCALE_NAME_MAX_LENGTH];
    const LCID language = MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT);
    const int length = LCIDToLocaleName(language, wide, LOCALE_NAME_MAX_LENGTH, 0);

    return length > 0 && WideCharToMultiByte(CP_UTF8, 0, wide, -1, out_language, (int)capacity, NULL, NULL) > 0;
}

#else

/* ========================================================================== */
/* POSIX: threads                                                             */
/* ========================================================================== */

CHECK_FITS(plib_os_mutex_t, pthread_mutex_t);
CHECK_FITS(plib_os_condition_t, pthread_cond_t);
CHECK_FITS(plib_os_thread_t, pthread_t);

void plib_os_mutex_init(plib_os_mutex_t *const mutex)
{
    pthread_mutex_init((pthread_mutex_t *)(void *)mutex->storage, NULL);
}

void plib_os_mutex_destroy(plib_os_mutex_t *const mutex)
{
    pthread_mutex_destroy((pthread_mutex_t *)(void *)mutex->storage);
}

void plib_os_mutex_lock(plib_os_mutex_t *const mutex)
{
    pthread_mutex_lock((pthread_mutex_t *)(void *)mutex->storage);
}

void plib_os_mutex_unlock(plib_os_mutex_t *const mutex)
{
    pthread_mutex_unlock((pthread_mutex_t *)(void *)mutex->storage);
}

void plib_os_condition_init(plib_os_condition_t *const condition)
{
    pthread_cond_init((pthread_cond_t *)(void *)condition->storage, NULL);
}

void plib_os_condition_destroy(plib_os_condition_t *const condition)
{
    pthread_cond_destroy((pthread_cond_t *)(void *)condition->storage);
}

void plib_os_condition_wait(plib_os_condition_t *const condition, plib_os_mutex_t *const mutex)
{
    pthread_cond_wait((pthread_cond_t *)(void *)condition->storage, (pthread_mutex_t *)(void *)mutex->storage);
}

void plib_os_condition_wake_all(plib_os_condition_t *const condition)
{
    pthread_cond_broadcast((pthread_cond_t *)(void *)condition->storage);
}

static void *run_thread(void *const argument)
{
    const plib_os_thread_t *const thread = (const plib_os_thread_t *)argument;

    thread->run(thread->user);
    return NULL;
}

bool plib_os_thread_start(plib_os_thread_t *const thread, void (*const run)(void *user), void *const user)
{
    thread->run = run;
    thread->user = user;

    pthread_t handle;

    if (pthread_create(&handle, NULL, run_thread, thread) != 0)
    {
        return false;
    }

    memcpy(thread->storage, &handle, sizeof(handle));
    return true;
}

void plib_os_thread_join(plib_os_thread_t *const thread)
{
    pthread_t handle;

    memcpy(&handle, thread->storage, sizeof(handle));
    pthread_join(handle, NULL);
}

int32_t plib_os_get_processor_count(void)
{
    const long count = sysconf(_SC_NPROCESSORS_ONLN);

    return (count > 0) ? (int32_t)count : 1;
}

uint64_t plib_os_get_thread_id(void)
{
    const pthread_t self = pthread_self();
    uint64_t id = 0;

    /* A number on Linux, a pointer on macOS. */
    memcpy(&id, &self, (sizeof(self) < sizeof(id)) ? sizeof(self) : sizeof(id));
    return id;
}

/* ========================================================================== */
/* POSIX: files                                                               */
/* ========================================================================== */

plib_result_t plib_os_read_file(const plib_core_api_t *const core, const char *const owner, const char *const path, const size_t max_size, void **const out_data, size_t *const out_size)
{
    struct stat info;

    *out_data = NULL;
    *out_size = 0;

    const int file = open(path, O_RDONLY);

    if (file < 0)
    {
        return (errno == ENOENT || errno == ENOTDIR) ? PLIB_ERROR_NOT_FOUND : PLIB_ERROR_PLATFORM;
    }

    plib_result_t result = (fstat(file, &info) == 0 && S_ISREG(info.st_mode)) ? PLIB_OK : PLIB_ERROR_PLATFORM;

    if (result == PLIB_OK && (unsigned long long)info.st_size > max_size)
    {
        result = PLIB_ERROR_CAPACITY;
    }

    if (result == PLIB_OK)
    {
        const size_t size = (size_t)info.st_size;
        unsigned char *const data = (unsigned char *)core->allocate(size + 1, 0, owner);
        size_t done = 0;

        if (data == NULL)
        {
            close(file);
            return PLIB_ERROR_OUT_OF_MEMORY;
        }

        while (done < size)
        {
            const ssize_t count = read(file, data + done, size - done);

            if (count <= 0 && !(count < 0 && errno == EINTR))
            {
                break;
            }

            done += (count > 0) ? (size_t)count : 0;
        }

        if (done == size)
        {
            data[size] = 0;
            *out_data = data;
            *out_size = size;
        }
        else
        {
            core->release(data);
            result = PLIB_ERROR_PLATFORM;
        }
    }

    close(file);
    return result;
}

plib_result_t plib_os_write_file(const char *const path, const void *const data, const size_t size)
{
    const int file = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    size_t done = 0;

    if (file < 0)
    {
        return PLIB_ERROR_PLATFORM;
    }

    while (done < size)
    {
        const ssize_t count = write(file, (const unsigned char *)data + done, size - done);

        if (count <= 0 && !(count < 0 && errno == EINTR))
        {
            break;
        }

        done += (count > 0) ? (size_t)count : 0;
    }

    const bool is_written = done == size && fsync(file) == 0;

    return (close(file) == 0 && is_written) ? PLIB_OK : PLIB_ERROR_PLATFORM;
}

bool plib_os_replace_file(const char *const from, const char *const to)
{
    return rename(from, to) == 0;
}

bool plib_os_remove_file(const char *const path)
{
    return unlink(path) == 0;
}

plib_os_stamp_t plib_os_get_stamp(const char *const path)
{
    struct stat info;
    plib_os_stamp_t stamp = { PLIB_OS_NO_TIME, 0 };

    if (stat(path, &info) != 0)
    {
        return stamp;
    }

#if defined(__APPLE__)
    const struct timespec write_time = info.st_mtimespec;
#else
    const struct timespec write_time = info.st_mtim;
#endif

    stamp.write_time = (int64_t)write_time.tv_sec * NANOSECONDS_PER_SECOND + (int64_t)write_time.tv_nsec;
    stamp.size = (int64_t)info.st_size;
    return stamp;
}

static bool make_one_folder(const char *const path)
{
    struct stat info;

    return mkdir(path, 0755) == 0 || (stat(path, &info) == 0 && S_ISDIR(info.st_mode));
}

bool plib_os_get_data_folder(char *const out_path, const size_t capacity)
{
    const char *const home = getenv("HOME");
    int length = -1;

#if defined(__APPLE__)
    if (home != NULL)
    {
        length = snprintf(out_path, capacity, "%s/Library/Application Support", home);
    }
#else
    const char *const data = getenv("XDG_DATA_HOME");

    if (data != NULL && data[0] == '/')
    {
        length = snprintf(out_path, capacity, "%s", data);
    }
    else if (home != NULL)
    {
        length = snprintf(out_path, capacity, "%s/.local/share", home);
    }
#endif

    return length > 0 && (size_t)length < capacity;
}

bool plib_os_get_language(char *const out_language, const size_t capacity)
{
    static const char *const names[] = { "LC_ALL", "LC_MESSAGES", "LANG" };

    for (int index = 0; index < 3; ++index)
    {
        const char *const value = getenv(names[index]);

        if (value != NULL && value[0] != '\0')
        {
            return (size_t)snprintf(out_language, capacity, "%s", value) < capacity;
        }
    }

    return false;
}

#endif

bool plib_os_make_folder(const char *const path)
{
    char part[PLIB_OS_MAX_PATH];
    const size_t length = strlen(path);

    if (length == 0 || length >= sizeof(part))
    {
        return false;
    }

    memcpy(part, path, length + 1);

    for (size_t index = 1; index < length; ++index)
    {
        if (part[index] == '/' || part[index] == '\\')
        {
            const char separator = part[index];

            /* Drives and folders that can't be created show up at the last step. */
            part[index] = '\0';
            make_one_folder(part);

            part[index] = separator;
        }
    }

    return make_one_folder(part);
}
