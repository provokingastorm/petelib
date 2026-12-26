/**
 * @file petelib_core.h
 * @brief The shared core: result codes, basic types, and the services (memory,
 * log, clock, random numbers, function tables) the host lends to every module.
 *
 * The host program owns the core.  Modules never reach for it themselves: they
 * are handed a plib_core_api_t pointer.  That matters for plugins in shared
 * libraries, because each library has its own copy of petelib's hidden data.
 *
 * @code{.c}
 * plib_core_init(NULL);                              // or a plib_core_config_t
 * const plib_core_api_t *core = plib_core_get_api();
 * ...
 * plib_core_shutdown();                              // logs what was not released
 * @endcode
 *
 * Calling plib_core_init is optional: without it the core uses malloc and
 * writes its log to stderr.
 *
 * @par Threads
 * Main thread only, unless a function says otherwise.
 *
 * @note This module does not depend on raylib.
 */

#ifndef PETELIB_CORE_H
#define PETELIB_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_CORE_MAX_NAME 32 /**< of owners and function tables, with the terminator */
#define PLIB_CORE_MAX_APIS 32 /**< function tables published at once */

    /* ====================================================================== */
    /* Results                                                                */
    /* ====================================================================== */

    /** @brief What every function that can fail returns.  Details go to the log. */
    typedef enum plib_result_e
    {
        PLIB_OK = 0,
        PLIB_ERROR_INVALID_ARGUMENT, /**< the caller passed something unusable */
        PLIB_ERROR_OUT_OF_MEMORY,
        PLIB_ERROR_NOT_FOUND,
        PLIB_ERROR_CORRUPT_DATA,
        PLIB_ERROR_UNSUPPORTED,
        PLIB_ERROR_CAPACITY, /**< a fixed or caller supplied space is too small */
        PLIB_ERROR_VERSION_MISMATCH,
        PLIB_ERROR_WOULD_BLOCK, /**< not possible right now; try again later */
        PLIB_ERROR_PLATFORM     /**< the operating system refused */
    } plib_result_t;

    /**
     * @brief A result as text, for logs.  Any thread.
     * @param result The result.
     * @return For example "out of memory".  Never NULL.
     */
    const char *plib_result_get_text(plib_result_t result);

    /* ====================================================================== */
    /* Types                                                                  */
    /* ====================================================================== */

    /** @brief Same layout as raylib's Vector2. */
    typedef struct plib_vec2_s
    {
        float x;
        float y;
    } plib_vec2_t;

    /** @brief Same layout as raylib's Vector3. */
    typedef struct plib_vec3_s
    {
        float x;
        float y;
        float z;
    } plib_vec3_t;

    /** @brief Same layout as raylib's Color. */
    typedef struct plib_color_s
    {
        unsigned char r;
        unsigned char g;
        unsigned char b;
        unsigned char a;
    } plib_color_t;

    typedef enum plib_log_level_e
    {
        PLIB_LOG_DEBUG = 0,
        PLIB_LOG_INFO,
        PLIB_LOG_WARNING,
        PLIB_LOG_ERROR
    } plib_log_level_t;

    /* ====================================================================== */
    /* Services lent to modules                                               */
    /* ====================================================================== */

    /** @brief The core's function table.  Later versions only add to the end. */
    typedef struct plib_core_api_s
    {
        uint32_t struct_size;
        /**
         * @brief Allocates memory.  The contents are not cleared.  Any thread.
         *
         * `alignment` is a power of two, or 0 for a default that suits every basic type.
         * `owner` names the module, for the leak report; it is copied.
         * @return NULL when out of memory or over the budget, or on a bad alignment.
         */
        void *(*allocate)(size_t size, size_t alignment, const char *owner);
        /** @brief Releases memory from `allocate`.  NULL is allowed.  Any thread. */
        void (*release)(void *memory);
        /** @brief Writes one line to the log, naming the module it is about.  Any thread. */
        void (*log)(plib_log_level_t level, const char *module, const char *message);
        /** @brief Seconds on a clock that never goes backwards.  Any thread. */
        double (*time_seconds)(void);
        /**
         * @brief The next number of a random stream.  Any thread, one thread per stream.
         *
         * `stream` holds the state: start it with any seed, 0 included.  The same seed always
         * gives the same numbers, on every platform.  Not for security.
         */
        uint32_t (*random_u32)(uint64_t *stream);
        /**
         * @brief Finds a published function table.
         * @return The table, if its major version equals `major` and its minor version is at
         *     least `minor`; otherwise NULL.
         */
        const void *(*find_api)(const char *name, uint16_t major, uint16_t minor);
    } plib_core_api_t;

    /* ====================================================================== */
    /* For the host                                                           */
    /* ====================================================================== */

    /** @brief How the host wants the core to work.  Zero fields use the defaults. */
    typedef struct plib_core_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_core_config_t) */
        void *user;           /**< passed to the hooks below */
        /** @brief Replaces malloc.  Set both hooks or neither.
         * Never called by two threads at once.  Must not use the core itself. */
        void *(*allocate)(void *user, size_t size);
        /** @brief Replaces free. */
        void (*release)(void *user, void *memory);
        /** @brief Receives the log instead of stderr.  When modules load in the background, it is
         * called from their threads too. */
        void (*log)(void *user, plib_log_level_t level, const char *module, const char *message);
        size_t memory_budget; /**< most bytes in use at once; 0 for no limit */
    } plib_core_config_t;

    /**
     * @brief One of the last lines of the log, for crash reports and on-screen logs.  Any thread.
     * @param age 0 for the newest line, up to 31.
     * @return "LEVEL: module: message", or NULL.  Later log lines overwrite the text.
     */
    const char *plib_core_get_recent_log(int32_t age);

    /** @brief What the modules have allocated. */
    typedef struct plib_core_memory_stats_s
    {
        size_t bytes;      /**< in use now, as asked for by the modules */
        size_t peak_bytes; /**< the highest `bytes` has been */
        size_t blocks;     /**< allocations not released yet */
    } plib_core_memory_stats_t;

    /**
     * @brief Sets the core up.  Call it before anything else in petelib.
     * @param config The settings, or NULL for the defaults.
     * @return PLIB_ERROR_INVALID_ARGUMENT for a bad config; PLIB_ERROR_WOULD_BLOCK while memory
     *     from the core is still in use, because it has to go back the way it came.
     */
    plib_result_t plib_core_init(const plib_core_config_t *config);

    /**
     * @brief Logs every allocation that was not released, then goes back to the defaults.
     *
     * While anything is still in use the settings stay, so that it can still be released.
     * @return The number of allocations that were not released.
     */
    size_t plib_core_shutdown(void);

    /**
     * @brief The function table to lend to modules.
     * @return The table.  Never NULL, and always the same address.
     */
    const plib_core_api_t *plib_core_get_api(void);

    /**
     * @brief How much memory is in use.
     * @param[out] out_stats Receives the numbers.
     * @param owner Count one module's memory (its `peak_bytes` is then 0), or NULL for all.
     */
    void plib_core_get_memory_stats(plib_core_memory_stats_t *out_stats, const char *owner);

    /**
     * @brief Makes a function table available to `find_api`.
     *
     * Publishing a name again with the same major version replaces its table.
     * @param name Unique name, for example "plib.navigation".
     * @param major Raised when callers must change.
     * @param minor Raised when functions are added at the end.
     * @param api The table.  Not copied, so it must stay valid until it is withdrawn.
     * @return PLIB_ERROR_INVALID_ARGUMENT, or PLIB_ERROR_CAPACITY when there are too many.
     */
    plib_result_t plib_core_publish_api(const char *name, uint16_t major, uint16_t minor, const void *api);

    /**
     * @brief Removes every version of a published table.
     * @param name Its name.
     * @return PLIB_ERROR_NOT_FOUND when it was not published.
     */
    plib_result_t plib_core_withdraw_api(const char *name);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_CORE_H */
