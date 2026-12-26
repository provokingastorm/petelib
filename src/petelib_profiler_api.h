/**
 * @file petelib_profiler_api.h
 * @brief Measures where a frame's time goes, as a function table.
 *
 * Put marks around parts of your code:
 *
 * @code{.c}
 * profiler->begin(marks, "enemies");
 * update_enemies(game);
 * profiler->end(marks);
 * @endcode
 *
 * Marks can be inside each other.  `draw_profile` in petelib_devtools_api.h shows
 * the result on screen, and write_trace saves the last seconds for
 * https://ui.perfetto.dev or Tracy (with its tracy-import-chrome).
 *
 * The game host makes one during development: `profiler` in plib_game_host_t.  In
 * a build to ship it is NULL, and every function here then does nothing.  So the
 * marks can stay in your code.
 *
 * @par What it costs
 * Some tenths of a microsecond per pair of marks, more when many threads mark at
 * once.  Mark work of at least some 10 microseconds, not each step of a loop.
 *
 * @par Threads
 * `begin`, `end` and set_thread_name: any thread.  The rest: main thread.
 */

#ifndef PETELIB_PROFILER_API_H
#define PETELIB_PROFILER_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_PROFILER_API_NAME "plib.profiler"
#define PLIB_PROFILER_API_MAJOR 1
#define PLIB_PROFILER_API_MINOR 0

#define PLIB_PROFILER_MAX_NAME 48   /**< longer names are cut */
#define PLIB_PROFILER_MAX_ZONES 512 /**< different names */
#define PLIB_PROFILER_MAX_THREADS 64
#define PLIB_PROFILER_MAX_DEPTH 32 /**< marks inside each other */

    typedef struct plib_profiler_s plib_profiler_t;

    typedef struct plib_profiler_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_profiler_config_t) */
        int32_t event_capacity; /**< pairs of marks kept for write_trace; 0 for 65536 */
    } plib_profiler_config_t;

    /** @brief All the marks with one name, on every thread. */
    typedef struct plib_profiler_zone_s
    {
        uint32_t struct_size; /**< set it before the call */
        char name[PLIB_PROFILER_MAX_NAME];
        int32_t depth;            /**< inside how many others it was last time */
        int32_t call_count;       /**< in the last frame */
        float last_milliseconds;  /**< in the last frame, all calls together */
        float average_milliseconds; /**< per frame, over the last dozens of frames */
        float peak_milliseconds;  /**< the worst of the last one or two seconds at 60 frames each */
    } plib_profiler_zone_t;

    typedef struct plib_profiler_api_s
    {
        uint32_t struct_size;
        /** @brief `config` may be NULL for the defaults. */
        plib_result_t (*create)(const plib_core_api_t *core, const plib_profiler_config_t *config, plib_profiler_t **out_profiler);
        /** @brief No other thread may be using it any more. */
        void (*destroy)(plib_profiler_t *profiler);
        /** @brief Starts a mark on this thread.  The name is copied. */
        void (*begin)(plib_profiler_t *profiler, const char *name);
        /** @brief Ends this thread's last mark. */
        void (*end)(plib_profiler_t *profiler);
        /** @brief Names this thread in the trace. */
        void (*set_thread_name)(plib_profiler_t *profiler, const char *name);
        /** @brief Ends a frame, which is itself a mark called "frame".  The game host calls it. */
        void (*next_frame)(plib_profiler_t *profiler);
        /** @brief Names with marks in the last seconds. */
        int32_t (*get_zone_count)(const plib_profiler_t *profiler);
        /** @brief The numbers of one name.  Zone 0 has the highest average. */
        plib_result_t (*get_zone)(const plib_profiler_t *profiler, int32_t zone, plib_profiler_zone_t *out_zone);
        /**
         * @brief Writes the last marks as a trace file (.json).  Holds up the frame.
         * @return PLIB_ERROR_NOT_FOUND when there are none.
         */
        plib_result_t (*write_trace)(plib_profiler_t *profiler, const char *path);
    } plib_profiler_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_profiler_api_t *plib_profiler_get_api(void);

    /** @brief The profiler as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_profiler_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_PROFILER_API_H */
