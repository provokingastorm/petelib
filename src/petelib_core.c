/**
 * @file petelib_core.c
 * @brief The shared core (see petelib_core.h).
 *
 * Deliberately does not include raylib.h: windows.h declares names that
 * clash with raylib's, and the core has to work without raylib.
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* clock_gettime */
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "petelib_core.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#include <windows.h>
#else
#include <time.h>
#endif

#define CORE_MODULE_NAME "core"
#define CORE_DEFAULT_ALIGNMENT 16
#define CORE_MESSAGE_SIZE 160
#define CORE_RECENT_LINES 32 /**< a power of two, so that the count may wrap */
#define CORE_RECENT_LINE_SIZE 200
#define CORE_MAX_SIZE (SIZE_MAX / 2)

/** @brief Sits right before the memory a module gets. */
typedef struct block_s
{
    struct block_s *previous;
    struct block_s *next;
    void *raw; /**< what the allocation hook returned */
    size_t size;
    char owner[PLIB_CORE_MAX_NAME]; /**< a copy: the owner's library may be gone */
} block_t;

typedef struct published_api_s
{
    char name[PLIB_CORE_MAX_NAME];
    uint16_t major;
    uint16_t minor;
    const void *api; /**< NULL: free slot */
} published_api_t;

/* The one place where petelib keeps shared data. */
static plib_core_config_t settings;
static block_t *first_block = NULL;
static plib_core_memory_stats_t stats;
static published_api_t published[PLIB_CORE_MAX_APIS];
static char recent_lines[CORE_RECENT_LINES][CORE_RECENT_LINE_SIZE];
static uint32_t recent_count = 0;

/* ========================================================================== */
/* Lock                                                                       */
/* ========================================================================== */

/* Guards the block list, the numbers and the recent log lines.  Held for a few instructions, or for
 * one call of the host's memory hooks. */
#if defined(_WIN32)
static volatile LONG memory_lock = 0;

static void lock_memory(void)
{
    while (InterlockedExchange(&memory_lock, 1) != 0)
    {
        Sleep(0);
    }
}

static void unlock_memory(void)
{
    InterlockedExchange(&memory_lock, 0);
}
#else
static volatile int memory_lock = 0;

static void lock_memory(void)
{
    const struct timespec moment = { 0, 1000 };

    while (__sync_lock_test_and_set(&memory_lock, 1) != 0)
    {
        nanosleep(&moment, NULL);
    }
}

static void unlock_memory(void)
{
    __sync_lock_release(&memory_lock);
}
#endif

/* ========================================================================== */
/* Results                                                                    */
/* ========================================================================== */

const char *plib_result_get_text(const plib_result_t result)
{
    switch (result)
    {
        case PLIB_OK:
            return "ok";

        case PLIB_ERROR_INVALID_ARGUMENT:
            return "invalid argument";

        case PLIB_ERROR_OUT_OF_MEMORY:
            return "out of memory";

        case PLIB_ERROR_NOT_FOUND:
            return "not found";

        case PLIB_ERROR_CORRUPT_DATA:
            return "corrupt data";

        case PLIB_ERROR_UNSUPPORTED:
            return "unsupported";

        case PLIB_ERROR_CAPACITY:
            return "not enough room";

        case PLIB_ERROR_VERSION_MISMATCH:
            return "version mismatch";

        case PLIB_ERROR_WOULD_BLOCK:
            return "not possible right now";

        case PLIB_ERROR_PLATFORM:
            return "operating system error";
    }

    return "unknown result";
}

/* ========================================================================== */
/* Services                                                                   */
/* ========================================================================== */

static void core_log(const plib_log_level_t level, const char *const module, const char *const message)
{
    static const char *const level_names[] = { "DEBUG", "INFO", "WARNING", "ERROR" };
    const char *const safe_module = (module != NULL) ? module : "?";
    const char *const safe_message = (message != NULL) ? message : "";
    const bool is_known = level >= PLIB_LOG_DEBUG && level <= PLIB_LOG_ERROR;

    lock_memory();
    snprintf(recent_lines[recent_count % CORE_RECENT_LINES], CORE_RECENT_LINE_SIZE, "%s: %s: %s", is_known ? level_names[level] : "?", safe_module, safe_message);

    recent_count += 1;

    unlock_memory();

    if (settings.log != NULL)
    {
        settings.log(settings.user, level, safe_module, safe_message);
        return;
    }

    fprintf(stderr, "%s: %s: %s\n", is_known ? level_names[level] : "?", safe_module, safe_message);
}

static void *allocate_locked(const size_t size, const size_t alignment, const char *const owner)
{
    const size_t wanted = (alignment > CORE_DEFAULT_ALIGNMENT) ? alignment : CORE_DEFAULT_ALIGNMENT;

    /* No object may be larger than half the address space, so the sums below can't wrap. */
    if (wanted > CORE_MAX_SIZE || size > CORE_MAX_SIZE - sizeof(block_t) - wanted)
    {
        return NULL;
    }

    if (settings.memory_budget > 0 && (stats.bytes > settings.memory_budget || size > settings.memory_budget - stats.bytes))
    {
        return NULL;
    }

    const size_t raw_size = size + sizeof(block_t) + wanted;
    void *const raw = (settings.allocate != NULL) ? settings.allocate(settings.user, raw_size) : malloc(raw_size);

    if (raw == NULL)
    {
        return NULL;
    }

    /* Room for the block first, then up to the next aligned address. */
    const size_t after_block = (size_t)((uintptr_t)raw % wanted) + sizeof(block_t);
    const size_t padding = (wanted - after_block % wanted) % wanted;
    unsigned char *const memory = (unsigned char *)raw + sizeof(block_t) + padding;
    block_t *const block = (block_t *)(void *)(memory - sizeof(block_t));

    block->previous = NULL;
    block->next = first_block;
    block->raw = raw;
    block->size = size;
    snprintf(block->owner, sizeof(block->owner), "%s", (owner != NULL) ? owner : "?");

    if (first_block != NULL)
    {
        first_block->previous = block;
    }

    first_block = block;

    stats.blocks += 1;
    stats.bytes += size;

    if (stats.bytes > stats.peak_bytes)
    {
        stats.peak_bytes = stats.bytes;
    }

    return memory;
}

static void *core_allocate(const size_t size, const size_t alignment, const char *const owner)
{
    if ((alignment & (alignment - 1)) != 0)
    {
        core_log(PLIB_LOG_ERROR, CORE_MODULE_NAME, "allocation with an alignment that is not a power of two");
        return NULL;
    }

    lock_memory();

    void *const memory = allocate_locked(size, alignment, owner);

    unlock_memory();
    return memory;
}

static void core_release(void *const memory)
{
    if (memory == NULL)
    {
        return;
    }

    lock_memory();

    block_t *const block = (block_t *)(void *)((unsigned char *)memory - sizeof(block_t));

    if (block->previous != NULL)
    {
        block->previous->next = block->next;
    }
    else
    {
        first_block = block->next;
    }

    if (block->next != NULL)
    {
        block->next->previous = block->previous;
    }

    stats.blocks -= 1;
    stats.bytes -= block->size;

    if (settings.release != NULL)
    {
        settings.release(settings.user, block->raw);
    }
    else
    {
        free(block->raw);
    }

    unlock_memory();
}

static double core_time_seconds(void)
{
#if defined(_WIN32)
    LARGE_INTEGER frequency;
    LARGE_INTEGER now;

    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart / (double)frequency.QuadPart;
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec + (double)now.tv_nsec * 1.0e-9;
#endif
}

/** @brief SplitMix64, upper half: any seed is fine, neighbouring ones included. */
static uint32_t core_random_u32(uint64_t *const stream)
{
    if (stream == NULL)
    {
        return 0;
    }

    *stream += UINT64_C(0x9E3779B97F4A7C15);

    uint64_t mixed = *stream;
    mixed = (mixed ^ (mixed >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    mixed = (mixed ^ (mixed >> 27)) * UINT64_C(0x94D049BB133111EB);
    mixed ^= mixed >> 31;
    return (uint32_t)(mixed >> 32);
}

static const void *core_find_api(const char *const name, const uint16_t major, const uint16_t minor)
{
    if (name == NULL)
    {
        return NULL;
    }

    for (int index = 0; index < PLIB_CORE_MAX_APIS; ++index)
    {
        const published_api_t *const entry = &published[index];

        if (entry->api != NULL && entry->major == major && entry->minor >= minor && strcmp(entry->name, name) == 0)
        {
            return entry->api;
        }
    }

    return NULL;
}

static const plib_core_api_t core_api = {
    .struct_size = sizeof(plib_core_api_t),
    .allocate = core_allocate,
    .release = core_release,
    .log = core_log,
    .time_seconds = core_time_seconds,
    .random_u32 = core_random_u32,
    .find_api = core_find_api,
};

/* ========================================================================== */
/* For the host                                                               */
/* ========================================================================== */

plib_result_t plib_core_init(const plib_core_config_t *const config)
{
    static const plib_core_config_t defaults = { .struct_size = sizeof(plib_core_config_t) };
    const plib_core_config_t *const wanted = (config != NULL) ? config : &defaults;

    if (wanted->struct_size < sizeof(plib_core_config_t) || (wanted->allocate == NULL) != (wanted->release == NULL))
    {
        core_log(PLIB_LOG_ERROR, CORE_MODULE_NAME, "init: struct_size is not set, or only one memory hook is");
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (stats.blocks > 0)
    {
        core_log(PLIB_LOG_ERROR, CORE_MODULE_NAME, "init: memory from the core is still in use");
        return PLIB_ERROR_WOULD_BLOCK;
    }

    settings = *wanted;
    memset(&stats, 0, sizeof(stats));
    memset(published, 0, sizeof(published));
    return PLIB_OK;
}

size_t plib_core_shutdown(void)
{
    for (const block_t *block = first_block; block != NULL; block = block->next)
    {
        char message[CORE_MESSAGE_SIZE];

        snprintf(message, sizeof(message), "%lu bytes were not released", (unsigned long)block->size);
        core_log(PLIB_LOG_WARNING, block->owner, message);
    }

    memset(published, 0, sizeof(published));

    if (stats.blocks == 0)
    {
        memset(&settings, 0, sizeof(settings));
        memset(&stats, 0, sizeof(stats));
    }

    return stats.blocks;
}

const char *plib_core_get_recent_log(const int32_t age)
{
    if (age < 0 || age >= CORE_RECENT_LINES || (uint32_t)age >= recent_count)
    {
        return NULL;
    }

    return recent_lines[(recent_count - 1 - (uint32_t)age) % CORE_RECENT_LINES];
}

const plib_core_api_t *plib_core_get_api(void)
{
    return &core_api;
}

void plib_core_get_memory_stats(plib_core_memory_stats_t *const out_stats, const char *const owner)
{
    if (out_stats == NULL)
    {
        return;
    }

    if (owner == NULL)
    {
        *out_stats = stats;
        return;
    }

    memset(out_stats, 0, sizeof(*out_stats));

    for (const block_t *block = first_block; block != NULL; block = block->next)
    {
        /* Long names were cut when they were stored. */
        if (strncmp(block->owner, owner, sizeof(block->owner) - 1) == 0)
        {
            out_stats->blocks += 1;
            out_stats->bytes += block->size;
        }
    }
}

plib_result_t plib_core_publish_api(const char *const name, const uint16_t major, const uint16_t minor, const void *const api)
{
    if (name == NULL || name[0] == '\0' || strlen(name) >= PLIB_CORE_MAX_NAME || api == NULL)
    {
        core_log(PLIB_LOG_ERROR, CORE_MODULE_NAME, "publish: the name or the table is missing, or the name is too long");
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    published_api_t *slot = NULL;

    for (int index = 0; index < PLIB_CORE_MAX_APIS; ++index)
    {
        published_api_t *const entry = &published[index];

        if (entry->api != NULL && entry->major == major && strcmp(entry->name, name) == 0)
        {
            slot = entry;
            break;
        }

        if (entry->api == NULL && slot == NULL)
        {
            slot = entry;
        }
    }

    if (slot == NULL)
    {
        core_log(PLIB_LOG_ERROR, CORE_MODULE_NAME, "publish: too many function tables");
        return PLIB_ERROR_CAPACITY;
    }

    snprintf(slot->name, sizeof(slot->name), "%s", name);
    slot->major = major;
    slot->minor = minor;
    slot->api = api;
    return PLIB_OK;
}

plib_result_t plib_core_withdraw_api(const char *const name)
{
    plib_result_t result = PLIB_ERROR_NOT_FOUND;

    if (name == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    for (int index = 0; index < PLIB_CORE_MAX_APIS; ++index)
    {
        if (published[index].api != NULL && strcmp(published[index].name, name) == 0)
        {
            memset(&published[index], 0, sizeof(published[index]));
            result = PLIB_OK;
        }
    }

    return result;
}
