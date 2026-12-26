/**
 * @file petelib_profiler_api.c
 * @brief The profiler (see petelib_profiler_api.h).
 *
 * One mutex guards everything.  It is held for a few dozen instructions per mark.
 */

#include <stdarg.h>
#include <stdio.h>

#include "petelib_internal.h"
#include "petelib_os.h"
#include "petelib_profiler_api.h"

#define DEFAULT_EVENTS 65536
#define MAX_EVENTS (1024 * 1024)
#define TABLE_SIZE 1024 /**< a power of two, and twice PLIB_PROFILER_MAX_ZONES so that a search ends soon */
#define PEAK_FRAMES 60
#define IDLE_FRAMES 120 /**< a name without marks for this long leaves the list */
#define AVERAGE_SHARE 0.05f /**< of the newest frame in the average */
#define FRAME_ZONE_NAME "frame"
#define MILLISECONDS 1000.0
#define MICROSECONDS 1000000.0

/* The most text for one event or thread, long names included. */
#define TRACE_LINE_SIZE 256

typedef struct zone_s
{
    char name[PLIB_PROFILER_MAX_NAME];
    int32_t depth;
    int32_t calls;     /**< in this frame, so far */
    double seconds;    /**< in this frame, so far */
    int32_t last_calls;
    float last_milliseconds;
    float average_milliseconds;
    float peak_milliseconds;     /**< in this group of PEAK_FRAMES */
    float old_peak_milliseconds; /**< in the group before */
    int32_t idle_frames;
    bool is_measured; /**< it was in at least one whole frame */
} zone_t;

typedef struct open_mark_s
{
    int32_t zone; /**< -1: there was no room for the name */
    double start;
} open_mark_t;

typedef struct thread_s
{
    uint64_t id;
    char name[PLIB_PROFILER_MAX_NAME];
    int32_t depth; /**< may be over the maximum; those marks are only counted */
    open_mark_t marks[PLIB_PROFILER_MAX_DEPTH];
} thread_t;

typedef struct event_s
{
    double start;
    float seconds;
    int16_t zone;
    int16_t thread;
} event_t;

struct plib_profiler_s
{
    const plib_core_api_t *core;
    plib_os_mutex_t mutex;
    double origin; /**< time 0 of the trace */
    double frame_start;
    int32_t frame_count;
    bool has_warned;

    int32_t zone_count;
    zone_t zones[PLIB_PROFILER_MAX_ZONES];
    int16_t table[TABLE_SIZE]; /**< zone + 1, by the hash of its name */
    int32_t order_count;
    int16_t order[PLIB_PROFILER_MAX_ZONES]; /**< the zones to show; changed by next_frame only */

    int32_t thread_count;
    thread_t threads[PLIB_PROFILER_MAX_THREADS];

    event_t *events; /**< a ring */
    int32_t event_capacity;
    int32_t event_count;
    int32_t next_event;
};

/* ========================================================================== */
/* Creating                                                                   */
/* ========================================================================== */

static plib_result_t create(const plib_core_api_t *const core, const plib_profiler_config_t *const config, plib_profiler_t **const out_profiler)
{
    if (out_profiler != NULL)
    {
        *out_profiler = NULL;
    }

    const bool is_config = config == NULL || (config->struct_size >= sizeof(*config) && config->event_capacity >= 0 && config->event_capacity <= MAX_EVENTS);

    if (core == NULL || out_profiler == NULL || !is_config)
    {
        return plib_internal_bad_call(core, PLIB_PROFILER_API_NAME, "create: a pointer is NULL, or a setting is out of range");
    }

    plib_profiler_t *const profiler = (plib_profiler_t *)plib_internal_allocate(core, PLIB_PROFILER_API_NAME, sizeof(*profiler));

    if (profiler == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    profiler->event_capacity = (config != NULL && config->event_capacity > 0) ? config->event_capacity : DEFAULT_EVENTS;
    profiler->events = (event_t *)plib_internal_allocate(core, PLIB_PROFILER_API_NAME, (size_t)profiler->event_capacity * sizeof(event_t));

    if (profiler->events == NULL)
    {
        core->release(profiler);
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    profiler->core = core;
    profiler->origin = core->time_seconds();
    profiler->frame_start = profiler->origin;

    plib_os_mutex_init(&profiler->mutex);

    *out_profiler = profiler;
    return PLIB_OK;
}

static void destroy(plib_profiler_t *const profiler)
{
    if (profiler != NULL)
    {
        plib_os_mutex_destroy(&profiler->mutex);
        profiler->core->release(profiler->events);
        profiler->core->release(profiler);
    }
}

/* ========================================================================== */
/* Marks                                                                      */
/* ========================================================================== */

/** @brief Finds or adds a name.  Call with the mutex held.  @return -1 when there is no room. */
static int32_t find_zone(plib_profiler_t *const profiler, const char *const name)
{
    char cut_name[PLIB_PROFILER_MAX_NAME];
    uint32_t hash = 2166136261u; /* FNV-1a */
    size_t length = 0;

    while (length < sizeof(cut_name) - 1 && name[length] != '\0')
    {
        cut_name[length] = name[length];
        hash = (hash ^ (unsigned char)name[length]) * 16777619u;
        length += 1;
    }

    cut_name[length] = '\0';

    uint32_t slot = hash % TABLE_SIZE;

    /* The table is at most half full, so there is always an empty slot. */
    while (profiler->table[slot] != 0)
    {
        const int32_t zone = profiler->table[slot] - 1;

        if (strcmp(profiler->zones[zone].name, cut_name) == 0)
        {
            return zone;
        }

        slot = (slot + 1) % TABLE_SIZE;
    }

    if (profiler->zone_count >= PLIB_PROFILER_MAX_ZONES)
    {
        return -1;
    }

    const int32_t zone = profiler->zone_count;

    memcpy(profiler->zones[zone].name, cut_name, length + 1);

    profiler->zone_count += 1;
    profiler->table[slot] = (int16_t)(zone + 1);
    return zone;
}

/** @brief This thread's marks.  Call with the mutex held.  @return NULL when there are too many threads. */
static thread_t *find_thread(plib_profiler_t *const profiler)
{
    const uint64_t id = plib_os_get_thread_id();

    for (int32_t index = 0; index < profiler->thread_count; ++index)
    {
        if (profiler->threads[index].id == id)
        {
            return &profiler->threads[index];
        }
    }

    if (profiler->thread_count >= PLIB_PROFILER_MAX_THREADS)
    {
        return NULL;
    }

    thread_t *const thread = &profiler->threads[profiler->thread_count];

    thread->id = id;
    profiler->thread_count += 1;
    snprintf(thread->name, sizeof(thread->name), "thread %d", (int)profiler->thread_count);
    return thread;
}

/** @brief Counts a finished mark.  Call with the mutex held. */
static void add_event(plib_profiler_t *const profiler, const thread_t *const thread, const int32_t zone_index, const int32_t depth, const double start, const double stop)
{
    zone_t *const zone = &profiler->zones[zone_index];
    event_t *const event = &profiler->events[profiler->next_event];

    zone->depth = depth;
    zone->calls += 1;
    zone->seconds += stop - start;

    event->start = start - profiler->origin;
    event->seconds = (float)(stop - start);
    event->zone = (int16_t)zone_index;
    event->thread = (int16_t)(thread - profiler->threads);

    profiler->next_event = (profiler->next_event + 1) % profiler->event_capacity;
    profiler->event_count += profiler->event_count < profiler->event_capacity;
}

static void begin(plib_profiler_t *const profiler, const char *const name)
{
    bool is_full = false;

    if (profiler == NULL)
    {
        return;
    }

    plib_os_mutex_lock(&profiler->mutex);

    thread_t *const thread = find_thread(profiler);

    if (thread != NULL)
    {
        if (thread->depth < PLIB_PROFILER_MAX_DEPTH)
        {
            open_mark_t *const mark = &thread->marks[thread->depth];

            mark->zone = find_zone(profiler, (name != NULL) ? name : "?");
            mark->start = profiler->core->time_seconds();
            is_full = mark->zone < 0;
        }
        else
        {
            is_full = true;
        }

        thread->depth += 1;
    }
    else
    {
        is_full = true;
    }

    const bool is_warning = is_full && !profiler->has_warned;

    profiler->has_warned = profiler->has_warned || is_full;

    plib_os_mutex_unlock(&profiler->mutex);

    if (is_warning)
    {
        profiler->core->log(PLIB_LOG_WARNING, PLIB_PROFILER_API_NAME, "some marks are left out: too many names, threads, or marks inside each other");
    }
}

static void end(plib_profiler_t *const profiler)
{
    if (profiler == NULL)
    {
        return;
    }

    const double now = profiler->core->time_seconds();

    plib_os_mutex_lock(&profiler->mutex);

    thread_t *const thread = find_thread(profiler);

    if (thread != NULL && thread->depth > 0)
    {
        thread->depth -= 1;

        if (thread->depth < PLIB_PROFILER_MAX_DEPTH && thread->marks[thread->depth].zone >= 0)
        {
            const open_mark_t *const mark = &thread->marks[thread->depth];

            add_event(profiler, thread, mark->zone, thread->depth, mark->start, now);
        }
    }

    plib_os_mutex_unlock(&profiler->mutex);
}

static void set_thread_name(plib_profiler_t *const profiler, const char *const name)
{
    if (profiler == NULL || name == NULL)
    {
        return;
    }

    plib_os_mutex_lock(&profiler->mutex);

    thread_t *const thread = find_thread(profiler);

    if (thread != NULL)
    {
        snprintf(thread->name, sizeof(thread->name), "%s", name);
    }

    plib_os_mutex_unlock(&profiler->mutex);
}

/* ========================================================================== */
/* Frames                                                                     */
/* ========================================================================== */

/** @brief Moves this frame's numbers into the ones to show. */
static void finish_zone(zone_t *const zone, const bool is_new_group)
{
    const float milliseconds = (float)(zone->seconds * MILLISECONDS);

    zone->last_calls = zone->calls;
    zone->last_milliseconds = milliseconds;
    zone->average_milliseconds = zone->is_measured ? zone->average_milliseconds + (milliseconds - zone->average_milliseconds) * AVERAGE_SHARE : milliseconds;
    zone->idle_frames = (zone->calls > 0) ? 0 : zone->idle_frames + 1;
    zone->is_measured = zone->is_measured || zone->calls > 0;

    if (is_new_group)
    {
        zone->old_peak_milliseconds = zone->peak_milliseconds;
        zone->peak_milliseconds = 0.0f;
    }

    if (milliseconds > zone->peak_milliseconds)
    {
        zone->peak_milliseconds = milliseconds;
    }

    zone->calls = 0;
    zone->seconds = 0.0;
}

/** @brief Lists the zones in use, the highest average first. */
static void sort_zones(plib_profiler_t *const profiler)
{
    profiler->order_count = 0;

    for (int32_t zone = 0; zone < profiler->zone_count; ++zone)
    {
        const zone_t *const added = &profiler->zones[zone];

        if (!added->is_measured || added->idle_frames >= IDLE_FRAMES)
        {
            continue;
        }

        int32_t place = profiler->order_count;

        while (place > 0 && profiler->zones[profiler->order[place - 1]].average_milliseconds < added->average_milliseconds)
        {
            profiler->order[place] = profiler->order[place - 1];
            place -= 1;
        }

        profiler->order[place] = (int16_t)zone;
        profiler->order_count += 1;
    }
}

static void next_frame(plib_profiler_t *const profiler)
{
    if (profiler == NULL)
    {
        return;
    }

    const double now = profiler->core->time_seconds();

    plib_os_mutex_lock(&profiler->mutex);

    const thread_t *const thread = find_thread(profiler);
    const int32_t frame_zone = find_zone(profiler, FRAME_ZONE_NAME);

    if (thread != NULL && frame_zone >= 0)
    {
        add_event(profiler, thread, frame_zone, 0, profiler->frame_start, now);
    }

    profiler->frame_start = now;
    profiler->frame_count = (profiler->frame_count + 1) % PEAK_FRAMES;

    for (int32_t zone = 0; zone < profiler->zone_count; ++zone)
    {
        finish_zone(&profiler->zones[zone], profiler->frame_count == 0);
    }

    sort_zones(profiler);
    plib_os_mutex_unlock(&profiler->mutex);
}

static int32_t get_zone_count(const plib_profiler_t *const profiler)
{
    return (profiler != NULL) ? profiler->order_count : 0;
}

static plib_result_t get_zone(const plib_profiler_t *const profiler, const int32_t zone, plib_profiler_zone_t *const out_zone)
{
    if (out_zone == NULL || out_zone->struct_size < sizeof(*out_zone))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const uint32_t struct_size = out_zone->struct_size;

    memset(out_zone, 0, sizeof(*out_zone));

    out_zone->struct_size = struct_size;

    if (profiler == NULL || zone < 0 || zone >= profiler->order_count)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    /* Only next_frame changes these numbers, on this same thread. */
    const zone_t *const source = &profiler->zones[profiler->order[zone]];

    memcpy(out_zone->name, source->name, sizeof(out_zone->name));

    out_zone->depth = source->depth;
    out_zone->call_count = source->last_calls;
    out_zone->last_milliseconds = source->last_milliseconds;
    out_zone->average_milliseconds = source->average_milliseconds;
    out_zone->peak_milliseconds = (source->peak_milliseconds > source->old_peak_milliseconds) ? source->peak_milliseconds : source->old_peak_milliseconds;
    return PLIB_OK;
}

/* ========================================================================== */
/* Traces                                                                     */
/* ========================================================================== */

/** @brief Copies a name without what would need escaping in JSON. */
static void copy_plain(char *const out_name, const char *const name)
{
    size_t length = 0;

    for (; length < PLIB_PROFILER_MAX_NAME - 1 && name[length] != '\0'; ++length)
    {
        const char letter = name[length];
        const bool is_special = letter == '"' || letter == '\\' || (unsigned char)letter < ' ';

        out_name[length] = is_special ? '_' : letter;
    }

    out_name[length] = '\0';
}

/** @brief Appends one line.  There is always room: see TRACE_LINE_SIZE. */
static size_t add_line(char *const text, const size_t size, const char *const format, ...)
{
    va_list arguments;

    va_start(arguments, format);

    const int length = vsnprintf(text + size, TRACE_LINE_SIZE, format, arguments);

    va_end(arguments);
    return size + (size_t)((length < TRACE_LINE_SIZE) ? length : TRACE_LINE_SIZE - 1);
}

/** @brief Writes the marks as Chrome's trace event format.  Call with the mutex held. */
static size_t format_trace(const plib_profiler_t *const profiler, char *const text)
{
    const int32_t first = (profiler->next_event - profiler->event_count + profiler->event_capacity) % profiler->event_capacity;
    char name[PLIB_PROFILER_MAX_NAME];
    size_t size = add_line(text, 0, "{\"displayTimeUnit\":\"ms\",\"traceEvents\":[\n");

    for (int32_t index = 0; index < profiler->thread_count; ++index)
    {
        copy_plain(name, profiler->threads[index].name);

        size = add_line(text, size, "{\"ph\":\"M\",\"name\":\"thread_name\",\"pid\":1,\"tid\":%d,\"args\":{\"name\":\"%s\"}},\n", (int)index + 1, name);
    }

    for (int32_t index = 0; index < profiler->event_count; ++index)
    {
        const event_t *const event = &profiler->events[(first + index) % profiler->event_capacity];
        const bool is_last = index + 1 == profiler->event_count;

        copy_plain(name, profiler->zones[event->zone].name);

        size = add_line(text, size, "{\"ph\":\"X\",\"name\":\"%s\",\"pid\":1,\"tid\":%d,\"ts\":%.3f,\"dur\":%.3f}%s\n", name, (int)event->thread + 1, event->start * MICROSECONDS, (double)event->seconds * MICROSECONDS, is_last ? "" : ",");
    }

    return add_line(text, size, "]}\n");
}

static plib_result_t write_trace(plib_profiler_t *const profiler, const char *const path)
{
    size_t size = 0;

    if (profiler == NULL || path == NULL || path[0] == '\0')
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    /* Room for the most there can be: other threads may go on marking until the lock below. */
    const size_t lines = (size_t)profiler->event_capacity + PLIB_PROFILER_MAX_THREADS + 2;
    char *const text = (char *)profiler->core->allocate(lines * TRACE_LINE_SIZE, 0, PLIB_PROFILER_API_NAME);

    if (text == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    plib_os_mutex_lock(&profiler->mutex);

    if (profiler->event_count > 0)
    {
        size = format_trace(profiler, text);
    }

    plib_os_mutex_unlock(&profiler->mutex);

    const plib_result_t result = (size > 0) ? plib_os_write_file(path, text, size) : PLIB_ERROR_NOT_FOUND;

    profiler->core->release(text);
    return result;
}

static const plib_profiler_api_t profiler_api = {
    .struct_size = sizeof(plib_profiler_api_t),
    .create = create,
    .destroy = destroy,
    .begin = begin,
    .end = end,
    .set_thread_name = set_thread_name,
    .next_frame = next_frame,
    .get_zone_count = get_zone_count,
    .get_zone = get_zone,
    .write_trace = write_trace,
};

PLIB_INTERNAL_DEFINE_PLUGIN(profiler, PROFILER, profiler_api, NULL, 0)
