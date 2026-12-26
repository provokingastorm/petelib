/**
 * @file petelib_crash_api.c
 * @brief Crash reports (see petelib_crash_api.h).
 *
 * The handlers run in a broken program, maybe in the middle of an allocation.
 * So they only use memory set aside earlier and simple system calls: no
 * malloc, no printf.
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* sigaction */
#endif

#if defined(__APPLE__)
#define _DARWIN_C_SOURCE /* sigaltstack */
#elif !defined(_WIN32)
#define _DEFAULT_SOURCE /* sigaltstack */
#endif

#include <signal.h>
#include <stdio.h>
#include <time.h>

#include "petelib_crash_api.h"
#include "petelib_internal.h"
#include "petelib_os.h"
#include "petelib_version.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#else
#include <fcntl.h>
#include <unistd.h>
#if defined(__GLIBC__) || defined(__APPLE__)
#include <execinfo.h>
#define HAS_BACKTRACE
#endif
#endif

#define REPORT_SIZE 16384
#define TEXT_SIZE 256
#define MAX_FRAMES 48
#define LOG_LINES 32
#define STACK_SIZE 65536
#define REPORT_PATH_SIZE (PLIB_OS_MAX_PATH + 64)

/** @brief Everything a handler needs, ready before anything goes wrong. */
static struct
{
    bool is_installed;
    volatile sig_atomic_t is_writing;
    char folder[PLIB_OS_MAX_PATH];
    char application[TEXT_SIZE];
    char version[TEXT_SIZE];
    char note[TEXT_SIZE];
    char path[REPORT_PATH_SIZE];
    char report[REPORT_SIZE];
    size_t length;
} crash;

/* ========================================================================== */
/* Text without printf                                                        */
/* ========================================================================== */

static size_t append(char *const text, size_t length, const size_t capacity, const char *const added)
{
    for (size_t index = 0; added[index] != '\0' && length + 1 < capacity; ++index)
    {
        text[length++] = added[index];
    }

    text[length] = '\0';
    return length;
}

static size_t append_number(char *const text, const size_t length, const size_t capacity, unsigned long long value, const unsigned int base)
{
    char digits[24];
    size_t start = sizeof(digits) - 1;

    digits[start] = '\0';

    do
    {
        digits[--start] = "0123456789abcdef"[value % base];
        value /= base;
    } while (value != 0);

    return append(text, length, capacity, &digits[start]);
}

static void add(const char *const text)
{
    crash.length = append(crash.report, crash.length, sizeof(crash.report), text);
}

static void add_number(const unsigned long long value)
{
    crash.length = append_number(crash.report, crash.length, sizeof(crash.report), value, 10);
}

static void add_address(const unsigned long long value)
{
    add("0x");

    crash.length = append_number(crash.report, crash.length, sizeof(crash.report), value, 16);
}

static void add_field(const char *const name, const char *const value)
{
    add(name);
    add(": ");
    add(value);
    add("\n");
}

/** @brief Starts a report: everything but the stack.  Sets the path, without an extension. */
static void begin_report(const char *const reason)
{
    const unsigned long long now = (unsigned long long)time(NULL);
    size_t length = append(crash.path, 0, sizeof(crash.path), crash.folder);

    length = append(crash.path, length, sizeof(crash.path), "/crash_");
    append_number(crash.path, length, sizeof(crash.path), now, 10);

    crash.length = 0;

    add_field("Application", crash.application);
    add_field("Version", crash.version);
    add_field("petelib", PLIB_VERSION_TEXT);
    add("Time: ");
    add_number(now);
    add(" (seconds since 1970, UTC)\n");
    add_field("Reason", reason);
    add_field("Note", crash.note);
    add("\nLast log lines, oldest first:\n");

    for (int32_t age = LOG_LINES - 1; age >= 0; --age)
    {
        const char *const line = plib_core_get_recent_log(age);

        if (line != NULL)
        {
            add("  ");
            add(line);
            add("\n");
        }
    }

    add("\nStack, newest first:\n");
}

#if defined(_WIN32)

/* ========================================================================== */
/* Windows                                                                    */
/* ========================================================================== */

typedef BOOL(WINAPI *write_dump_fn)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);

static write_dump_fn write_dump = NULL;
static LPTOP_LEVEL_EXCEPTION_FILTER old_filter = NULL;
static void (*old_abort)(int) = SIG_DFL;

static HANDLE create_file(const char *const extension)
{
    static wchar_t wide[REPORT_PATH_SIZE];
    static char path[REPORT_PATH_SIZE];

    append(path, append(path, 0, sizeof(path), crash.path), sizeof(path), extension);

    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, REPORT_PATH_SIZE) <= 0)
    {
        return INVALID_HANDLE_VALUE;
    }

    return CreateFileW(wide, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

/** @brief "game.exe+0x1234", which a debugger can turn into a line. */
static void add_place(const void *const address)
{
    static char name[MAX_PATH];
    HMODULE module = NULL;

    add("  ");
    add_address((unsigned long long)(uintptr_t)address);

    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (const char *)address, &module))
    {
        const DWORD length = GetModuleFileNameA(module, name, MAX_PATH);
        const char *start = name;

        name[(length < MAX_PATH) ? length : MAX_PATH - 1] = '\0';

        for (const char *character = name; *character != '\0'; ++character)
        {
            start = (*character == '\\') ? character + 1 : start;
        }

        add("  ");
        add(start);
        add("+");
        add_address((unsigned long long)((uintptr_t)address - (uintptr_t)module));
    }

    add("\n");
}

static bool write_all(const char *const reason, EXCEPTION_POINTERS *const exception)
{
    static void *frames[MAX_FRAMES];
    DWORD written = 0;

    begin_report(reason);

    if (exception != NULL)
    {
        add("  at");
        add_place(exception->ExceptionRecord->ExceptionAddress);
    }

    const USHORT count = CaptureStackBackTrace(1, MAX_FRAMES, frames, NULL);

    for (USHORT index = 0; index < count; ++index)
    {
        add_place(frames[index]);
    }

    const HANDLE file = create_file(".txt");

    if (file == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    const bool is_written = WriteFile(file, crash.report, (DWORD)crash.length, &written, NULL) && written == crash.length;

    CloseHandle(file);

    if (write_dump != NULL)
    {
        const HANDLE dump = create_file(".dmp");
        MINIDUMP_EXCEPTION_INFORMATION information = { GetCurrentThreadId(), exception, FALSE };

        if (dump != INVALID_HANDLE_VALUE)
        {
            write_dump(GetCurrentProcess(), GetCurrentProcessId(), dump, MiniDumpWithThreadInfo, (exception != NULL) ? &information : NULL, NULL, NULL);
            CloseHandle(dump);
        }
    }

    return is_written;
}

static LONG WINAPI on_exception(EXCEPTION_POINTERS *const exception)
{
    static char reason[64];

    if (!crash.is_writing)
    {
        crash.is_writing = 1;

        const size_t length = append(reason, 0, sizeof(reason), "exception 0x");

        append_number(reason, length, sizeof(reason), exception->ExceptionRecord->ExceptionCode, 16);
        write_all(reason, exception);
    }

    return (old_filter != NULL) ? old_filter(exception) : EXCEPTION_CONTINUE_SEARCH;
}

static void on_abort(const int signal_number)
{
    (void)signal_number;

    if (!crash.is_writing)
    {
        crash.is_writing = 1;
        write_all("abort", NULL);
    }
}

static bool install_handlers(void)
{
    const HMODULE library = LoadLibraryExA("dbghelp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ULONG spare_stack = STACK_SIZE;

    if (library != NULL && write_dump == NULL)
    {
        const FARPROC function = GetProcAddress(library, "MiniDumpWriteDump");

        memcpy(&write_dump, &function, sizeof(write_dump));
    }

    SetThreadStackGuarantee(&spare_stack); /* for a stack overflow on this thread */

    old_filter = SetUnhandledExceptionFilter(on_exception);
    old_abort = signal(SIGABRT, on_abort);
    return true;
}

static void remove_handlers(void)
{
    SetUnhandledExceptionFilter(old_filter);
    signal(SIGABRT, (old_abort != SIG_ERR) ? old_abort : SIG_DFL);
}

#else

/* ========================================================================== */
/* POSIX                                                                      */
/* ========================================================================== */

static const struct
{
    int number;
    const char *name;
} signals[] = {
    { SIGSEGV, "SIGSEGV: bad memory access" },
    { SIGBUS, "SIGBUS: bad memory access" },
    { SIGILL, "SIGILL: bad instruction" },
    { SIGFPE, "SIGFPE: arithmetic error" },
    { SIGABRT, "SIGABRT: abort" },
};

#define SIGNAL_COUNT (sizeof(signals) / sizeof(signals[0]))

static struct sigaction old_actions[SIGNAL_COUNT];
static stack_t old_stack;
static char handler_stack[STACK_SIZE];

static bool write_text(const int file, const char *const text, const size_t length)
{
    size_t done = 0;

    while (done < length)
    {
        const ssize_t count = write(file, text + done, length - done);

        if (count <= 0)
        {
            return false;
        }

        done += (size_t)count;
    }

    return true;
}

static bool write_all(const char *const reason, const void *const address)
{
    static char path[REPORT_PATH_SIZE];

    begin_report(reason);

    if (address != NULL)
    {
        add("  bad address ");
        add_address((unsigned long long)(uintptr_t)address);
        add("\n");
    }

    append(path, append(path, 0, sizeof(path), crash.path), sizeof(path), ".txt");

    const int file = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);

    if (file < 0)
    {
        return false;
    }

    const bool is_written = write_text(file, crash.report, crash.length);

#if defined(HAS_BACKTRACE)
    static void *frames[MAX_FRAMES];

    backtrace_symbols_fd(frames, backtrace(frames, MAX_FRAMES), file);
#endif

    close(file);
    return is_written;
}

static void on_signal(const int number, siginfo_t *const information, void *const context)
{
    size_t index = 0;

    (void)context;

    while (index + 1 < SIGNAL_COUNT && signals[index].number != number)
    {
        index += 1;
    }

    if (!crash.is_writing)
    {
        crash.is_writing = 1;
        write_all(signals[index].name, (number == SIGSEGV || number == SIGBUS) ? information->si_addr : NULL);
    }

    /* Back in the program, the same instruction fails again, now with the old handler. */
    sigaction(number, &old_actions[index], NULL);

    if (information->si_code <= 0)
    {
        raise(number); /* sent by a program, so it would not come back by itself */
    }
}

static bool install_handlers(void)
{
    struct sigaction action;
    stack_t stack;

    memset(&action, 0, sizeof(action));
    memset(&stack, 0, sizeof(stack));

    stack.ss_sp = handler_stack;
    stack.ss_size = sizeof(handler_stack);
    sigaltstack(&stack, &old_stack); /* for a stack overflow on this thread */

#if defined(HAS_BACKTRACE)
    void *frame = NULL;

    backtrace(&frame, 1); /* loads what it needs now, not in a handler */
#endif

    action.sa_sigaction = on_signal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);

    for (size_t index = 0; index < SIGNAL_COUNT; ++index)
    {
        if (sigaction(signals[index].number, &action, &old_actions[index]) != 0)
        {
            return false;
        }
    }

    return true;
}

static void remove_handlers(void)
{
    for (size_t index = 0; index < SIGNAL_COUNT; ++index)
    {
        sigaction(signals[index].number, &old_actions[index], NULL);
    }

    sigaltstack(&old_stack, NULL);
}

#endif

/* ========================================================================== */
/* The table                                                                  */
/* ========================================================================== */

static void set_text(char *const out_text, const size_t capacity, const char *const text)
{
    append(out_text, 0, capacity, (text != NULL) ? text : "");
}

static void uninstall(void)
{
    if (crash.is_installed)
    {
        remove_handlers();

        crash.is_installed = false;
    }
}

static plib_result_t install(const plib_core_api_t *const core, const plib_crash_config_t *const config)
{
    if (core == NULL || config == NULL || config->struct_size < sizeof(*config) || config->folder == NULL || config->folder[0] == '\0' || strlen(config->folder) >= sizeof(crash.folder))
    {
        return plib_internal_bad_call(core, PLIB_CRASH_API_NAME, "install: a pointer is NULL, or the folder is too long");
    }

    if (!plib_os_make_folder(config->folder))
    {
        core->log(PLIB_LOG_ERROR, PLIB_CRASH_API_NAME, "the folder for crash reports can't be created");
        return PLIB_ERROR_PLATFORM;
    }

    uninstall();
    memset(&crash, 0, sizeof(crash));
    set_text(crash.folder, sizeof(crash.folder), config->folder);
    set_text(crash.application, sizeof(crash.application), config->application);
    set_text(crash.version, sizeof(crash.version), config->version);

    crash.is_installed = install_handlers();
    return crash.is_installed ? PLIB_OK : PLIB_ERROR_PLATFORM;
}

static void set_note(const char *const note)
{
    set_text(crash.note, sizeof(crash.note), note);
}

static plib_result_t write_report(const char *const reason, char *const out_path, const size_t capacity)
{
    if (out_path != NULL && capacity > 0)
    {
        out_path[0] = '\0';
    }

    if (reason == NULL || !crash.is_installed)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (!write_all(reason, NULL))
    {
        return PLIB_ERROR_PLATFORM;
    }

    if (out_path != NULL)
    {
        const int length = snprintf(out_path, capacity, "%s.txt", crash.path);

        return (length > 0 && (size_t)length < capacity) ? PLIB_OK : PLIB_ERROR_CAPACITY;
    }

    return PLIB_OK;
}

static const plib_crash_api_t crash_api = {
    .struct_size = sizeof(plib_crash_api_t),
    .install = install,
    .uninstall = uninstall,
    .set_note = set_note,
    .write_report = write_report,
};

PLIB_INTERNAL_DEFINE_PLUGIN(crash, CRASH, crash_api, NULL, 0)
